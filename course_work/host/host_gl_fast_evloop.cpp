// XRT host for DP-HLS Kernel #1 (Global Linear), stock (host_gl.cpp) and dphls_fast (host_gl_fast.cpp) builds, with the
// single-event-loop issue path of host/host_tp_evloop.cpp (notes/twopiece/HW_RESULTS.md §11).
// Same input packing, penalties, output line format and JSON keys as host_gl_fast.cpp:
//   built with -DFAST_IO  -> block-major inputs (dphls_fast FAST_IO kernels; replaces host_gl_fast.cpp)
//   built without         -> [pos][block] inputs (stock / pre-cut kernels; replaces host_gl.cpp)
// Issue path:
//   --mode evloop (default): ONE thread keeps all CUs fed. Each CU owns `--inflight` pre-built xrt::run objects, reused
//        (set_arg + start); the thread polls the oldest outstanding run of every CU with the non-blocking run.state()
//        (a CU completes its runs in issue order) and restarts a slot as soon as it completes. It never blocks in
//        run.wait().
//   --mode threads: one issuing thread per CU blocking in wait(), with the same reused run objects.
//   --pin LIST: pthread affinity (evloop: the issuing thread on LIST[0]; threads: CU c on LIST[c % n]).
//   --idle-wait S: after the xclbin, BOs and runs exist and the inputs are synced, sleep S seconds before the first
//        kernel run (board power with this xclbin loaded and the CUs idle); JSON idle_start_epoch / idle_end_epoch.
// Passes are barriered (every CU finishes its batch list before the next pass), as host_gl*.cpp, so
// sustain_aligns_per_s = passes x pairs / time has the same meaning as before.
// Batch -> CU mapping is static (b % nk), as host_gl*.cpp: the BOs live in each CU's HBM bank (group_id).
// HOST_CU_TIMES=1: per pass, one stderr line "cu_done_s t_1 ... t_nk". JSON adds "host", "mode", "pin",
// "cu_spread_kernel_s" (max - min CU finish time per timed kernel pass) and "cu_spread_sustain_s" (median, max).
// Watchdog: no completion on any CU for 20 s, or a run in an error/abort state -> per-CU state dump, exit 5.
//
// Build: scripts/build_host_gl_evloop.sh <NB> <LEN> <fio|noio>
// Usage: as host_gl_fast.cpp plus [--mode evloop|threads] [--pin LIST] [--idle-wait S]
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>

#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <deque>
#include <thread>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef MAX_QUERY_LENGTH
#error "define MAX_QUERY_LENGTH/MAX_REFERENCE_LENGTH/N_BLOCKS"
#endif
static const int QL = MAX_QUERY_LENGTH, RL = MAX_REFERENCE_LENGTH, NB = N_BLOCKS, TBL = QL + RL;
static const int INT_FRAC_BITS = TYPE_FRAC_BITS;  // fraction bits of type_t (ap_fixed<W,I>: W-I)

// sub-buffer stride: 64 B (one 512-b AXI beat). 4 KB strides overflowed a 256 MB HBM pseudo-channel at 100k pairs.
static size_t align4k(size_t x) { return (x + 63) & ~size_t(63); }
static uint8_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }
using clk = std::chrono::high_resolution_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }
static double wall() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

#ifdef LONG_TILE
typedef int32_t idx_h;  // kernel idx_t = int under LONG_TILE (params.h)
#else
typedef int16_t idx_h;  // kernel idx_t = short
#endif
static const size_t SZ_Q = (size_t)QL * NB, SZ_R = (size_t)RL * NB, SZ_LEN = sizeof(idx_h) * NB, SZ_PEN = 6 * NB,
                    SZ_TBI = sizeof(idx_h) * NB, SZ_TB = (size_t)TBL * NB;

struct CU {
    xrt::kernel k;
    xrt::bo q, r, ql, rl, pen, tbi, tbj, tb;
    std::vector<int> batches;  // global batch ids served by this CU
    std::vector<xrt::bo> sq, sr, sql, srl, spen, stbi, stbj, stb;
    std::vector<xrt::run> slots;  // `inflight` reusable run objects
};

static std::vector<int> parse_cpus(const std::string &s) {
    std::vector<int> v;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, ',')) {
        if (tok.empty()) continue;
        auto d = tok.find('-');
        if (d == std::string::npos) v.push_back(std::stoi(tok));
        else for (int c = std::stoi(tok.substr(0, d)); c <= std::stoi(tok.substr(d + 1)); c++) v.push_back(c);
    }
    return v;
}
static void pin_self(int cpu) {
    cpu_set_t cs;
    CPU_ZERO(&cs);
    CPU_SET(cpu, &cs);
    if (pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs) != 0) std::fprintf(stderr, "WARNING: pin to cpu %d failed\n", cpu);
}

int main(int argc, char **argv) {
    std::string xclbin, pairs_path, out_path, bdf = "0000:02:00.1", mode = "evloop", pin;
    int nk = 1, kb = 1, kb_balance = 0, inflight = 4, reps = 5, duration = 0, idle_wait = 0, match = 2, mismatch = -3, gap = -1;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto nx = [&]() { if (i + 1 >= argc) { std::cerr << "missing value for " << a << "\n"; std::exit(2); } return std::string(argv[++i]); };
        if (a == "--xclbin") xclbin = nx();
        else if (a == "--pairs") pairs_path = nx();
        else if (a == "--out") out_path = nx();
        else if (a == "--nk") nk = std::stoi(nx());
        else if (a == "--kb") kb = std::stoi(nx());
        else if (a == "--kb-balance") kb_balance = 1;  // 2026-11-21: shrink kb so the call count is a multiple of nk
        else if (a == "--inflight") inflight = std::stoi(nx());
        else if (a == "--reps") reps = std::stoi(nx());
        else if (a == "--bdf") bdf = nx();
        else if (a == "--duration") duration = std::stoi(nx());
        else if (a == "--idle-wait") idle_wait = std::stoi(nx());
        else if (a == "--mode") mode = nx();
        else if (a == "--pin") pin = nx();
        else if (a == "--match") match = std::stoi(nx());
        else if (a == "--mismatch") mismatch = std::stoi(nx());
        else if (a == "--gap") gap = std::stoi(nx());
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
    if (mode != "evloop" && mode != "threads") { std::cerr << "--mode evloop|threads\n"; return 2; }
#ifdef CONST_SCORE
    // fixed-scoring bitstreams (notes/nws_const/NOTES.md: dphls_short4_const built with -DCONST_SCORE): the cell table
    // has the scoring compiled in (include/diff.h CONST_SMM / CONST_SMX = DiffSm of match / mismatch; default 4 / -1 =
    // match 2 / mismatch -3 / gap -1). Refuse any scoring that does not map to it (same rule as DiffConstAdmit), before
    // the device is opened. Built by scripts/build_host_gl_evloop_kb_const.sh -> host/bin/..._const.
    {
#ifndef CONST_SMM
#define CONST_SMM 4
#endif
#ifndef CONST_SMX
#define CONST_SMX -1
#endif
        auto dsm = [](int s, int g) { int v = s - 2 * g; return v < -1 ? -1 : (v > 7 ? 7 : v); };  // diff.h DiffSm, FAST_DIFF_W 3
        const bool fits = std::max(match, mismatch) - 2 * gap <= 7;                                 // DiffScoringFits
        if (!fits || dsm(match, gap) != CONST_SMM || dsm(mismatch, gap) != CONST_SMX) {
            std::fprintf(stderr, "CONST_SCORE host: scoring %d/%d/%d maps to sm %d/%d, the bitstream table is %d/%d; rejected\n",
                         match, mismatch, gap, dsm(match, gap), dsm(mismatch, gap), CONST_SMM, CONST_SMX);
            return 4;
        }
        std::fprintf(stderr, "CONST_SCORE host: scoring %d/%d/%d admitted (table %d/%d)\n", match, mismatch, gap, CONST_SMM, CONST_SMX);
    }
#endif
    const std::vector<int> cpus = parse_cpus(pin);
    if (inflight < 1) inflight = 1;
#ifndef FAST_KB
    if (kb != 1) { std::cerr << "--kb needs a host built with -DFAST_KB\n"; return 2; }
#endif
    if (kb < 1) kb = 1;
    if (reps < 1) reps = 1;
    // ---- load pairs
    std::vector<std::pair<std::string, std::string>> pairs;
    {
        std::ifstream f(pairs_path);
        if (!f) { std::cerr << "cannot open " << pairs_path << "\n"; return 2; }
        std::string q, r;
        while (f >> q >> r) {
            if ((int)q.size() > QL || (int)r.size() > RL) { std::cerr << "pair too long\n"; return 2; }
            pairs.emplace_back(q, r);
        }
    }
    if (pairs.empty()) { std::cerr << "no pairs\n"; return 2; }
    // one host "batch" = one kernel call = kb hardware batches of NB pairs, packed back to back (FAST_KB)
    const int npairs = pairs.size(), nhb = (npairs + NB - 1) / NB, kb_req = kb;
    // --kb-balance (2026-11-21, notes/short4/fp/FLOORPLAN.md Task 2): calls go to CUs round-robin (b % nk), so a call
    // count that is not a multiple of nk leaves CUs idle (KB 5000 at 200k pairs = 5 calls on 4 CUs: CU0 runs 2, makespan
    // x2). Keep kb as an upper bound and use the smallest kb that gives ceil(calls / nk) * nk calls.
    if (kb_balance && nk > 1) { const int c0 = (nhb + kb - 1) / kb, c1 = (c0 + nk - 1) / nk * nk; kb = (nhb + c1 - 1) / c1; }
    const int nbatch = (nhb + kb - 1) / kb;
    const size_t CQ = SZ_Q * kb, CR = SZ_R * kb, CLEN = SZ_LEN * kb, CPEN = SZ_PEN * kb, CTBI = SZ_TBI * kb + 64 /* 2026-11-30: +64 B slack per call slot — the wide AxiW (SHORT_AXIW_WIDE) writes up to 64 B past kb*SZ_TBI when kb mod 8 is 1..4 */, CTB = SZ_TB * kb;

    // ---- device
    xrt::device dev(bdf);
    auto uuid = dev.load_xclbin(xclbin);
    std::vector<CU> cus(nk);
    for (int c = 0; c < nk; c++) {
        std::string name = "seq_align_multiple_static:{seq_align_multiple_static_" + std::to_string(c + 1) + "}";
        cus[c].k = xrt::kernel(dev, uuid, name);
    }
    for (int b = 0; b < nbatch; b++) cus[b % nk].batches.push_back(b);

    auto enc_pen = [&](int v) -> int16_t { return (int16_t)(v * (1 << INT_FRAC_BITS)); };
    for (int c = 0; c < nk; c++) {
        CU &u = cus[c];
        const size_t nb = u.batches.size();
        auto mk = [&](size_t per, int arg) { return xrt::bo(dev, std::max<size_t>(1, nb) * align4k(per), u.k.group_id(arg)); };
        u.q = mk(CQ, 0); u.r = mk(CR, 1); u.ql = mk(CLEN, 2); u.rl = mk(CLEN, 3); u.pen = mk(CPEN, 4);
        u.tbi = mk(CTBI, 5); u.tbj = mk(CTBI, 6); u.tb = mk(CTB, 7);
        auto *pq = u.q.map<uint8_t *>(); auto *pr = u.r.map<uint8_t *>();
        auto *pql = u.ql.map<uint8_t *>(); auto *prl = u.rl.map<uint8_t *>(); auto *ppen = u.pen.map<uint8_t *>();
        for (size_t i = 0; i < nb; i++) {
            const int b = u.batches[i];
            for (int h = 0; h < kb; h++) {
            const int hb = b * kb + h;  // hardware batch
            uint8_t *bq = pq + i * align4k(CQ) + h * SZ_Q, *br = pr + i * align4k(CR) + h * SZ_R;
            idx_h *bql = (idx_h *)(pql + i * align4k(CLEN) + h * SZ_LEN), *brl = (idx_h *)(prl + i * align4k(CLEN) + h * SZ_LEN);
            int16_t *bpen = (int16_t *)(ppen + i * align4k(CPEN) + h * SZ_PEN);
            std::memset(bq, 0, SZ_Q); std::memset(br, 0, SZ_R);
            for (int j = 0; j < NB; j++) {
                const int p = std::min(hb * NB + j, npairs - 1);  // pad the last batch/call with a valid pair
                const auto &qs = pairs[p].first, &rs = pairs[p].second;
#ifdef FAST_IO
                for (size_t x = 0; x < qs.size(); x++) bq[(size_t)j * QL + x] = b2n(qs[x]);  // [block][pos]
                for (size_t x = 0; x < rs.size(); x++) br[(size_t)j * RL + x] = b2n(rs[x]);
#else
                for (size_t x = 0; x < qs.size(); x++) bq[x * NB + j] = b2n(qs[x]);  // [pos][block]
                for (size_t x = 0; x < rs.size(); x++) br[x * NB + j] = b2n(rs[x]);
#endif
                bql[j] = qs.size(); brl[j] = rs.size();
                bpen[3 * j + 0] = enc_pen(mismatch); bpen[3 * j + 1] = enc_pen(match); bpen[3 * j + 2] = enc_pen(gap);
            }
            }
            auto sub = [&](xrt::bo &p, size_t per) { return xrt::bo(p, per, i * align4k(per)); };
            u.sq.push_back(sub(u.q, CQ)); u.sr.push_back(sub(u.r, CR)); u.sql.push_back(sub(u.ql, CLEN));
            u.srl.push_back(sub(u.rl, CLEN)); u.spen.push_back(sub(u.pen, CPEN)); u.stbi.push_back(sub(u.tbi, CTBI));
            u.stbj.push_back(sub(u.tbj, CTBI)); u.stb.push_back(sub(u.tb, CTB));
        }
        const int ns = (int)std::max<size_t>(1, std::min<size_t>(inflight, std::max<size_t>(1, nb)));
        for (int s = 0; s < ns; s++) u.slots.emplace_back(u.k);
    }
    auto sync_in = [&]() { for (auto &u : cus) for (auto *bo : {&u.q, &u.r, &u.ql, &u.rl, &u.pen}) bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); };
    auto sync_out = [&]() { for (auto &u : cus) for (auto *bo : {&u.tbi, &u.tbj, &u.tb}) bo->sync(XCL_BO_SYNC_BO_FROM_DEVICE); };
    auto start_slot = [kb](CU &u, int s, size_t i) {
        xrt::run &r = u.slots[s];
        r.set_arg(0, u.sq[i]); r.set_arg(1, u.sr[i]); r.set_arg(2, u.sql[i]); r.set_arg(3, u.srl[i]);
        r.set_arg(4, u.spen[i]); r.set_arg(5, u.stbi[i]); r.set_arg(6, u.stbj[i]); r.set_arg(7, u.stb[i]);
#ifdef FAST_KB
        r.set_arg(8, kb);
#else
        (void)kb;
#endif
        r.start();
    };
    auto fatal_state = [](ert_cmd_state st) {
        return st == ERT_CMD_STATE_ERROR || st == ERT_CMD_STATE_ABORT || st == ERT_CMD_STATE_TIMEOUT ||
               st == ERT_CMD_STATE_NORESPONSE || st == ERT_CMD_STATE_SKERROR || st == ERT_CMD_STATE_SKCRASHED;
    };
    auto die = [&](const char *why, int c, int st) {
        std::fprintf(stderr, "FATAL: %s (cu %d state %d)\n", why, c, st);
        for (int k = 0; k < nk; k++) {
            std::fprintf(stderr, "  cu %d slot states:", k);
            for (auto &r : cus[k].slots) std::fprintf(stderr, " %d", (int)r.state());
            std::fprintf(stderr, "\n");
        }
        std::fflush(stderr);
        std::_Exit(5);
    };
    // One barriered pass over every CU's batch list. spread (optional): max-min CU finish time is appended.
    auto run_pass = [&](std::vector<double> *spread) {
        std::vector<double> cu_done(nk, 0.0);
        const auto t0 = clk::now();
        if (mode == "threads") {
            std::vector<std::thread> th;
            for (int c = 0; c < nk; c++)
                th.emplace_back([&, c]() {
                    if (!cpus.empty()) pin_self(cpus[c % cpus.size()]);
                    CU &u = cus[c];
                    const int ns = u.slots.size();
                    const size_t nb = u.batches.size();
                    std::deque<int> q;  // outstanding slots in issue order
                    size_t nxt = 0;
                    for (int s = 0; s < ns && nxt < nb; s++) { start_slot(u, s, nxt++); q.push_back(s); }
                    while (!q.empty()) {
                        const int s = q.front(); q.pop_front();
                        const auto st = u.slots[s].wait();
                        if (fatal_state(st)) die("run failed", c, st);
                        if (nxt < nb) { start_slot(u, s, nxt++); q.push_back(s); }
                    }
                    cu_done[c] = secs(t0, clk::now());
                });
            for (auto &t : th) t.join();
        } else {
            std::vector<std::deque<int>> q(nk);
            std::vector<std::vector<int>> freel(nk);
            std::vector<size_t> nxt(nk, 0);
            for (int c = 0; c < nk; c++) for (int s = (int)cus[c].slots.size() - 1; s >= 0; s--) freel[c].push_back(s);
            int live = nk;
            std::vector<char> fin(nk, 0);
            auto last_progress = clk::now();
            while (live > 0) {
                bool prog = false;
                for (int c = 0; c < nk; c++) {
                    if (fin[c]) continue;
                    CU &u = cus[c];
                    const size_t nb = u.batches.size();
                    while (!q[c].empty()) {
                        const auto st = u.slots[q[c].front()].state();
                        if (st == ERT_CMD_STATE_COMPLETED) {
                            freel[c].push_back(q[c].front()); q[c].pop_front(); prog = true;
                        } else if (fatal_state(st)) die("run failed", c, st);
                        else break;
                    }
                    while (!freel[c].empty() && nxt[c] < nb) {
                        const int s = freel[c].back(); freel[c].pop_back();
                        start_slot(u, s, nxt[c]++); q[c].push_back(s); prog = true;
                    }
                    if (q[c].empty() && nxt[c] >= nb) { fin[c] = 1; live--; cu_done[c] = secs(t0, clk::now()); }
                }
                if (prog) last_progress = clk::now();
                else if (secs(last_progress, clk::now()) > 20.0) die("no completion for 20 s", -1, -1);
            }
        }
        if (std::getenv("HOST_CU_TIMES")) {
            std::fprintf(stderr, "cu_done_s");
            for (int c = 0; c < nk; c++) std::fprintf(stderr, " %.4f", cu_done[c]);
            std::fprintf(stderr, "\n");
        }
        if (spread) spread->push_back(*std::max_element(cu_done.begin(), cu_done.end()) - *std::min_element(cu_done.begin(), cu_done.end()));
    };
    if (!cpus.empty() && mode == "evloop") pin_self(cpus[0]);

    // ---- optional idle window (xclbin loaded, BOs allocated and synced, no kernel run yet)
    sync_in();
    double idle_start = 0, idle_end = 0;
    if (idle_wait > 0) {
        idle_start = wall();
        std::this_thread::sleep_for(std::chrono::seconds(idle_wait));
        idle_end = wall();
    }
    // ---- warm-up + correctness pass
    run_pass(nullptr);
    sync_out();
    {
        std::ofstream fo(out_path);
        for (int b = 0; b < nbatch; b++) {
            CU &u = cus[b % nk];
            const size_t i = b / nk;
            for (int h = 0; h < kb; h++) {
            const int hb = b * kb + h;
            const idx_h *tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(CTBI) + h * SZ_TBI);
            const idx_h *tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(CTBI) + h * SZ_TBI);
            const uint8_t *tb = u.tb.map<uint8_t *>() + i * align4k(CTB) + h * SZ_TB;
            for (int j = 0; j < NB && hb * NB + j < npairs; j++) {
                fo << (hb * NB + j) << " 0 " << tbi[j] << ' ' << tbj[j] << " 0 ";
                for (int k = 0; k < TBL; k++) {
                    const int v = tb[(size_t)k * NB + j] & 7;
                    fo << v;
                    if (v == 0) break;
                }
                fo << '\n';
            }
            }
        }
    }
    // ---- every-pass check (2026-11-23): snapshot the warm-up outputs (checked against the oracle by the card scripts)
    // and byte-compare the outputs of every e2e pass and of the sustained phase against them.
    std::vector<std::vector<uint8_t>> snap_ref;
    auto snap_take = [&]() { std::vector<std::vector<uint8_t>> v; for (auto &u : cus) for (auto *bo : {&u.tbi, &u.tbj, &u.tb})
        { const uint8_t *m = bo->map<uint8_t *>(); v.emplace_back(m, m + bo->size()); } return v; };
    snap_ref = snap_take();
    int verify_passes = 0, verify_bad = 0;
    // parsed records (what the oracle checks: end coords + path up to its terminator), for the diagnostic below
    auto parsed = [&]() { std::vector<std::string> out;
        for (int b = 0; b < nbatch; b++) { CU &u = cus[b % nk]; const size_t i = b / nk;
            for (int h = 0; h < kb; h++) { const int hb = b * kb + h;
                const idx_h *tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(CTBI) + h * SZ_TBI);
                const idx_h *tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(CTBI) + h * SZ_TBI);
                const uint8_t *tb = u.tb.map<uint8_t *>() + i * align4k(CTB) + h * SZ_TB;
                for (int j = 0; j < NB && hb * NB + j < npairs; j++) { std::string r = std::to_string(tbi[j]) + ' ' + std::to_string(tbj[j]) + ' ';
                    for (int k = 0; k < TBL; k++) { const int v = tb[(size_t)k * NB + j] & 7; r += char('0' + v); if (v == 0) break; }
                    out.push_back(r); } } }
        return out; };
    std::vector<std::string> parsed_ref;
    // 2026-11-25: verify_bad counts passes whose PARSED records (end coords + path to its terminator, what the oracle
    // checks) differ from the warm-up. Raw BO bytes past a path's terminator are don't-care (R0 leaves them varying):
    // they are counted separately as verify_bad_raw.
    parsed_ref = parsed();
    int verify_bad_raw = 0;
    auto snap_check = [&]() { verify_passes++; if (snap_take() != snap_ref) verify_bad_raw++;
        { auto cur = parsed(); int nd = 0, first = -1;
            for (size_t x = 0; x < cur.size(); x++) if (cur[x] != parsed_ref[x]) { nd++; if (first < 0) first = (int)x; }
            if (nd) verify_bad++;
            if (nd || std::getenv("VERIFY_DIAG")) std::fprintf(stderr, "VERIFY_DIAG pass %d: raw %s, parsed records differing %d / %zu (first pair %d, cu %d)\n",
                verify_passes, snap_take() != snap_ref ? "DIFF" : "same", nd, cur.size(), first, first < 0 ? -1 : (first / NB / kb) % nk);
            if (first >= 0) std::fprintf(stderr, "  ref: %.120s\n  cur: %.120s\n", parsed_ref[first].c_str(), cur[first].c_str()); } };
    // ---- timed runs
    std::vector<double> t_kern, t_e2e, spread_kernel, spread_sus;
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); run_pass(&spread_kernel); auto b = clk::now();
        t_kern.push_back(secs(a, b));
    }
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); sync_in(); run_pass(nullptr); sync_out(); auto b = clk::now();
        t_e2e.push_back(secs(a, b));
        snap_check();
    }
    // ---- optional sustained phase for power measurement (kernel-only barriered passes for `duration` seconds)
    double dur_s = 0, dur_start = 0, dur_end = 0;
    long dur_passes = 0;
    if (duration > 0) {
        dur_start = wall();
        auto a = clk::now();
        while (secs(a, clk::now()) < duration) { run_pass(&spread_sus); dur_passes++; }
        dur_s = secs(a, clk::now());
        dur_end = wall();
        sync_out(); snap_check();
    }
    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    const double tk = med(t_kern), te = med(t_e2e);
    double cells = 0;
    for (auto &p : pairs) cells += (double)p.first.size() * p.second.size();
#ifdef FAST_IO
    const char *io = "fast_io";
#else
    const char *io = "stock_io";
#endif
    std::printf("{\"host\": \"host_gl_fast_evloop\", \"io\": \"%s\", \"mode\": \"%s\", \"pin\": \"%s\",\n", io, mode.c_str(), pin.c_str());
    std::printf(" \"verify_passes\": %d, \"verify_bad\": %d, \"verify_bad_raw\": %d, \"verify_mode\": \"parsed\",\n", verify_passes, verify_bad, verify_bad_raw);
    std::printf(" \"pairs\": %d, \"batches\": %d, \"kb\": %d, \"kb_req\": %d, \"nk\": %d, \"nb\": %d, \"inflight\": %d, \"reps\": %d,\n", npairs, nbatch, kb, kb_req, nk, NB, inflight, reps);
    std::printf(" \"kernel_s\": [");
    for (size_t i = 0; i < t_kern.size(); i++) std::printf("%s%.6f", i ? ", " : "", t_kern[i]);
    std::printf("], \"e2e_s\": [");
    for (size_t i = 0; i < t_e2e.size(); i++) std::printf("%s%.6f", i ? ", " : "", t_e2e[i]);
    std::printf("], \"cu_spread_kernel_s\": [");
    for (size_t i = 0; i < spread_kernel.size(); i++) std::printf("%s%.4f", i ? ", " : "", spread_kernel[i]);
    std::printf("],\n \"kernel_median_s\": %.6f, \"e2e_median_s\": %.6f,\n", tk, te);
    if (idle_wait > 0) std::printf(" \"idle_wait_s\": %d, \"idle_start_epoch\": %.3f, \"idle_end_epoch\": %.3f,\n", idle_wait, idle_start, idle_end);
    if (duration > 0) {
        std::printf(" \"sustain_s\": %.3f, \"sustain_passes\": %ld, \"sustain_aligns_per_s\": %.1f, \"sustain_start_epoch\": %.3f, \"sustain_end_epoch\": %.3f,\n",
                    dur_s, dur_passes, dur_passes * (double)npairs / dur_s, dur_start, dur_end);
        if (!spread_sus.empty())
            std::printf(" \"cu_spread_sustain_s\": [%.4f, %.4f],\n", med(spread_sus), *std::max_element(spread_sus.begin(), spread_sus.end()));
    }
    std::printf(" \"aligns_per_s_kernel\": %.1f, \"aligns_per_s_e2e\": %.1f, \"gcups_kernel\": %.4f, \"gcups_e2e\": %.4f}\n",
                npairs / tk, npairs / te, cells / tk / 1e9, cells / te / 1e9);
    return 0;
}
