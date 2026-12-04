// XRT host for DP-HLS *banded* global two-piece affine (dphls_tp_banded, kernels/banding_global_two_piece_affine) on the
// Alveo U50: copy of host/host_tp_evloop.cpp (same kernel interface, input packing, 7 x int16 penalty struct, event loop,
// output format, JSON keys) plus, for banding (notes/banded_tp/RESULTS.md):
//   -DBANDWIDTH=N at build time (must equal the xclbin's); a pair whose global end cell is outside the band
//        (not Q-BW <= R <= Q+BW-1, tpb_host_check.h) is not run: a 1x1 dummy takes its slot and its output line is the
//        sentinel "<id> 9 -1 -1 1 X" (tools/tp_band_ref.py expects it); JSON "inadmissible";
//   --packed sep|r39 admission uses the banded lower bound (tpb_packed_scoring_ok);
//   --idle-wait S: after the xclbin, BOs and runs exist and the inputs are synced, sleep S s before the first kernel run
//        (loaded-idle board power; JSON idle_start_epoch / idle_end_epoch), as host_gl_fast_evloop.cpp;
//   JSON cells_band (cells inside the band, the cells the kernel computes) and cells_full (Q x R) with gcups_band_* and
//        gcups_full_* (full-matrix-equivalent); gcups_kernel keeps host_tp_evloop's meaning (= Q x R, full-equivalent).
// --- original header (host_tp_evloop.cpp) ---
//   --mode evloop (default): ONE thread keeps all CUs fed. Each CU owns `--inflight` pre-built xrt::run objects that
//        are reused (set_arg + start) instead of constructing a new run per batch; the thread polls the oldest
//        outstanding run of every CU with the non-blocking run.state() (a CU completes its runs in issue order) and
//        restarts a slot as soon as it completes. It never blocks in run.wait(), so one slow CU cannot starve the
//        others (the head-of-line stall noted in host_kern_lp.cpp).
//   --mode threads: one issuing thread per CU as host_tp.cpp, but with the same reused run objects (isolates
//        "run reuse" from "single event loop").
//   --pin LIST (e.g. 1-9 or 2,4,6): pthread affinity. evloop: the issuing thread on LIST[0]; threads: CU c on
//        LIST[c % n]. Default: no pinning.
//   --stream 1: the --duration phase streams continuously (each CU cycles over its batch list, no barrier between
//        passes); throughput = completed batches x NB / time. Default 0 = barriered passes, as host_tp.cpp.
//   Batch -> CU mapping is static (b % nk), as host_tp.cpp: the BOs live in each CU's HBM bank (group_id).
//   HOST_CU_TIMES=1: per pass, one stderr line "cu_done_s t_1 ... t_nk" (as host_tp.cpp). JSON adds "host",
//   "mode", "pin", "stream", "cu_spread_kernel_s" (max-min CU finish time per timed kernel pass).
//   Watchdog: no completion on any CU for 20 s, or a run in an error/abort state -> per-CU state dump, exit 5.
//
// Build (on node08): scripts/build_host_tp_evloop.sh <NB> <LEN>  -> host/bin/host_tp_evloop_nb<NB>_L<LEN>_lt
// Usage: as host_tp.cpp plus [--mode evloop|threads] [--pin LIST] [--stream 0|1]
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

#include "tpb_host_check.h"

#ifndef MAX_QUERY_LENGTH
#error "define MAX_QUERY_LENGTH/MAX_REFERENCE_LENGTH/N_BLOCKS"
#endif
#ifndef BANDWIDTH
#error "define BANDWIDTH (the xclbin's -DBANDWIDTH)"
#endif
#ifndef LONG_TILE
#error "host_tpb_evloop supports LONG_TILE builds only (int32 idx_t, ap_fixed<16,16> scores, NINF -30000)"
#endif
static const int QL = MAX_QUERY_LENGTH, RL = MAX_REFERENCE_LENGTH, NB = N_BLOCKS, TBL = QL + RL;
static const long TP_NINF = -30000, TP_TMIN = -32768, TP_TMAX = 32767;  // params.h LONG_TILE: NINF, ap_fixed<16,16>

// sub-buffer stride: 64 B (one 512-b AXI beat). 4 KB strides overflowed a 256 MB HBM pseudo-channel at 100k pairs.
static size_t align4k(size_t x) { return (x + 63) & ~size_t(63); }
static uint8_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }
using clk = std::chrono::high_resolution_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }

typedef int32_t idx_h;  // kernel idx_t = int under LONG_TILE (params.h)
static const int NPEN = 7;  // open, extend, mismatch, match, linear_gap, long_open, long_extend
static const size_t SZ_Q = (size_t)QL * NB, SZ_R = (size_t)RL * NB, SZ_LEN = sizeof(idx_h) * NB, SZ_PEN = 2 * NPEN * NB,
                    SZ_TBI = sizeof(idx_h) * NB, SZ_TB = (size_t)TBL * NB;

struct CU {
    xrt::kernel k;
    // one big BO per argument; each batch is a 64-B-aligned slice (sub-buffer)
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
    std::string xclbin, pairs_path, out_path, bdf = "0000:02:00.1", packed, mode = "evloop", pin;
    int nk = 1, inflight = 4, reps = 5, duration = 0, stream = 0, idle_wait = 0;
    int match = 2, mismatch = -4, open = -4, extend = -2, lopen = -24, lext = -1;  // minimap2 map-ont
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto nx = [&]() { if (i + 1 >= argc) { std::cerr << "missing value for " << a << "\n"; std::exit(2); } return std::string(argv[++i]); };
        if (a == "--xclbin") xclbin = nx();
        else if (a == "--pairs") pairs_path = nx();
        else if (a == "--out") out_path = nx();
        else if (a == "--packed") packed = nx();
        else if (a == "--nk") nk = std::stoi(nx());
        else if (a == "--inflight") inflight = std::stoi(nx());
        else if (a == "--reps") reps = std::stoi(nx());
        else if (a == "--bdf") bdf = nx();
        else if (a == "--duration") duration = std::stoi(nx());
        else if (a == "--mode") mode = nx();
        else if (a == "--pin") pin = nx();
        else if (a == "--stream") stream = std::stoi(nx());
        else if (a == "--idle-wait") idle_wait = std::stoi(nx());
        else if (a == "--match") match = std::stoi(nx());
        else if (a == "--mismatch") mismatch = std::stoi(nx());
        else if (a == "--open") open = std::stoi(nx());
        else if (a == "--extend") extend = std::stoi(nx());
        else if (a == "--long-open") lopen = std::stoi(nx());
        else if (a == "--long-extend") lext = std::stoi(nx());
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
    if (packed != "none" && packed != "sep" && packed != "r39") {
        std::cerr << "--packed none|sep|r39 is required (the build's traceback layout)\n"; return 2;
    }
    if (mode != "evloop" && mode != "threads") { std::cerr << "--mode evloop|threads\n"; return 2; }
    const std::vector<int> cpus = parse_cpus(pin);
    if (inflight < 1) inflight = 1;
    // ---- admission check (before touching the device). bin ("none") stores the raw 7-bit pointer: any scoring.
    if (packed != "none" &&
        !tpb_packed_scoring_ok(match, mismatch, open, extend, lopen, lext, QL, RL, BANDWIDTH, TP_NINF, TP_TMIN, TP_TMAX, packed == "r39")) {
        std::fprintf(stderr, "TP_CHECK: scoring match %d mismatch %d open %d extend %d long_open %d long_extend %d is not "
                     "admissible for the %s layout at L%d BW%d (tpb_host_check.h); use a bin build\n",
                     match, mismatch, open, extend, lopen, lext, packed.c_str(), QL, BANDWIDTH);
        return 3;
    }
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
    std::vector<char> admit(pairs.size());
    long n_inadm = 0;
    for (size_t p = 0; p < pairs.size(); p++) {
        admit[p] = tpb_pair_admissible(pairs[p].first.size(), pairs[p].second.size(), BANDWIDTH);
        if (!admit[p]) n_inadm++;
    }
    static const std::pair<std::string, std::string> dummy("A", "A");
    const int npairs = pairs.size(), nbatch = (npairs + NB - 1) / NB;
    // ---- device
    xrt::device dev(bdf);
    auto uuid = dev.load_xclbin(xclbin);
    std::vector<CU> cus(nk);
    for (int c = 0; c < nk; c++) {
        std::string name = "seq_align_multiple_static:{seq_align_multiple_static_" + std::to_string(c + 1) + "}";
        cus[c].k = xrt::kernel(dev, uuid, name);
    }
    for (int b = 0; b < nbatch; b++) cus[b % nk].batches.push_back(b);

    for (int c = 0; c < nk; c++) {
        CU &u = cus[c];
        const size_t nb = u.batches.size();
        auto mk = [&](size_t per, int arg) { return xrt::bo(dev, std::max<size_t>(1, nb) * align4k(per), u.k.group_id(arg)); };
        u.q = mk(SZ_Q, 0); u.r = mk(SZ_R, 1); u.ql = mk(SZ_LEN, 2); u.rl = mk(SZ_LEN, 3); u.pen = mk(SZ_PEN, 4);
        u.tbi = mk(SZ_TBI, 5); u.tbj = mk(SZ_TBI, 6); u.tb = mk(SZ_TB, 7);
        auto *pq = u.q.map<uint8_t *>(); auto *pr = u.r.map<uint8_t *>();
        auto *pql = u.ql.map<uint8_t *>(); auto *prl = u.rl.map<uint8_t *>(); auto *ppen = u.pen.map<uint8_t *>();
        for (size_t i = 0; i < nb; i++) {
            const int b = u.batches[i];
            uint8_t *bq = pq + i * align4k(SZ_Q), *br = pr + i * align4k(SZ_R);
            idx_h *bql = (idx_h *)(pql + i * align4k(SZ_LEN)), *brl = (idx_h *)(prl + i * align4k(SZ_LEN));
            int16_t *bpen = (int16_t *)(ppen + i * align4k(SZ_PEN));
            std::memset(bq, 0, SZ_Q); std::memset(br, 0, SZ_R);
            for (int j = 0; j < NB; j++) {
                const int p = std::min(b * NB + j, npairs - 1);  // pad last batch with a valid pair
                const auto &pp = admit[p] ? pairs[p] : dummy;     // out-of-band end cell: run a 1x1 dummy instead
                const auto &qs = pp.first, &rs = pp.second;
                for (size_t x = 0; x < qs.size(); x++) bq[x * NB + j] = b2n(qs[x]);  // [pos][block]
                for (size_t x = 0; x < rs.size(); x++) br[x * NB + j] = b2n(rs[x]);
                bql[j] = qs.size(); brl[j] = rs.size();
                // ap_fixed<16,16>: the raw 16-bit word is the integer (no fraction bits)
                int16_t *pj = bpen + NPEN * j;
                pj[0] = (int16_t)open; pj[1] = (int16_t)extend; pj[2] = (int16_t)mismatch; pj[3] = (int16_t)match;
                pj[4] = 0; pj[5] = (int16_t)lopen; pj[6] = (int16_t)lext;
            }
            auto sub = [&](xrt::bo &p, size_t per) { return xrt::bo(p, per, i * align4k(per)); };
            u.sq.push_back(sub(u.q, SZ_Q)); u.sr.push_back(sub(u.r, SZ_R)); u.sql.push_back(sub(u.ql, SZ_LEN));
            u.srl.push_back(sub(u.rl, SZ_LEN)); u.spen.push_back(sub(u.pen, SZ_PEN)); u.stbi.push_back(sub(u.tbi, SZ_TBI));
            u.stbj.push_back(sub(u.tbj, SZ_TBI)); u.stb.push_back(sub(u.tb, SZ_TB));
        }
        const int ns = (int)std::max<size_t>(1, std::min<size_t>(inflight, std::max<size_t>(1, nb)));
        for (int s = 0; s < ns; s++) u.slots.emplace_back(u.k);
    }
    auto sync_in = [&]() { for (auto &u : cus) for (auto *bo : {&u.q, &u.r, &u.ql, &u.rl, &u.pen}) bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); };
    auto sync_out = [&]() { for (auto &u : cus) for (auto *bo : {&u.tbi, &u.tbj, &u.tb}) bo->sync(XCL_BO_SYNC_BO_FROM_DEVICE); };
    auto start_slot = [](CU &u, int s, size_t i) {
        xrt::run &r = u.slots[s];
        r.set_arg(0, u.sq[i]); r.set_arg(1, u.sr[i]); r.set_arg(2, u.sql[i]); r.set_arg(3, u.srl[i]);
        r.set_arg(4, u.spen[i]); r.set_arg(5, u.stbi[i]); r.set_arg(6, u.stbj[i]); r.set_arg(7, u.stb[i]);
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
    std::vector<double> spread_kernel;
    // One pass over every CU's batch list (or, with stop_at set, a continuous stream until stop_at; returns the number
    // of batches completed). cu_done: per-CU finish time of its last run of the pass.
    auto run_pass = [&](bool streaming, double stop_s, std::vector<double> *spread) -> long {
        std::vector<double> cu_done(nk, 0.0);
        long completed = 0;
        const auto t0 = clk::now();
        if (mode == "threads") {
            std::vector<std::thread> th;
            std::vector<long> comp(nk, 0);
            for (int c = 0; c < nk; c++)
                th.emplace_back([&, c]() {
                    if (!cpus.empty()) pin_self(cpus[c % cpus.size()]);
                    CU &u = cus[c];
                    const int ns = u.slots.size();
                    std::deque<int> q;  // outstanding slots in issue order
                    size_t nxt = 0;
                    long issued = 0;
                    const size_t nb = u.batches.size();
                    auto more = [&]() { return streaming ? secs(t0, clk::now()) < stop_s : nxt < nb; };
                    for (int s = 0; s < ns && more(); s++) { start_slot(u, s, nxt % nb); nxt++; issued++; q.push_back(s); }
                    while (!q.empty()) {
                        const int s = q.front(); q.pop_front();
                        const auto st = u.slots[s].wait();
                        if (fatal_state(st)) die("run failed", c, st);
                        comp[c]++;
                        if (more()) { start_slot(u, s, nxt % nb); nxt++; issued++; q.push_back(s); }
                    }
                    cu_done[c] = secs(t0, clk::now());
                });
            for (auto &t : th) t.join();
            for (int c = 0; c < nk; c++) completed += comp[c];
        } else {
            std::vector<std::deque<int>> q(nk);
            std::vector<std::vector<int>> freel(nk);
            std::vector<size_t> nxt(nk, 0);
            for (int c = 0; c < nk; c++) for (int s = (int)cus[c].slots.size() - 1; s >= 0; s--) freel[c].push_back(s);
            int live = nk;
            std::vector<char> fin(nk, 0);
            auto last_progress = clk::now();
            bool stop = false;
            while (live > 0) {
                bool prog = false;
                if (streaming && !stop && secs(t0, clk::now()) >= stop_s) stop = true;
                for (int c = 0; c < nk; c++) {
                    if (fin[c]) continue;
                    CU &u = cus[c];
                    const size_t nb = u.batches.size();
                    while (!q[c].empty()) {
                        const auto st = u.slots[q[c].front()].state();
                        if (st == ERT_CMD_STATE_COMPLETED) {
                            freel[c].push_back(q[c].front()); q[c].pop_front(); completed++; prog = true;
                        } else if (fatal_state(st)) die("run failed", c, st);
                        else break;
                    }
                    const bool more_ok = streaming ? !stop : true;
                    while (!freel[c].empty() && more_ok && (streaming || nxt[c] < nb)) {
                        const int s = freel[c].back(); freel[c].pop_back();
                        start_slot(u, s, nxt[c] % nb); nxt[c]++; q[c].push_back(s); prog = true;
                    }
                    if (q[c].empty() && (streaming ? stop : nxt[c] >= nb)) { fin[c] = 1; live--; cu_done[c] = secs(t0, clk::now()); }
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
        return completed;
    };
    auto run_all = [&]() { run_pass(false, 0, nullptr); };
    // evloop: pin the issuing (main) thread only now, after the device, kernels, BOs and runs exist, so that threads
    // XRT created during setup keep the full mask
    if (!cpus.empty() && mode == "evloop") pin_self(cpus[0]);
    auto wall = []() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };

    // ---- warm-up + correctness pass
    sync_in();
    // ---- optional idle window (xclbin loaded, BOs allocated and synced, no kernel run yet)
    double idle_start = 0, idle_end = 0;
    if (idle_wait > 0) {
        idle_start = wall();
        std::this_thread::sleep_for(std::chrono::seconds(idle_wait));
        idle_end = wall();
    }
    run_all();
    sync_out();
    long null_steps = 0, full_lines = 0;
    {
        std::ofstream fo(out_path);
        for (int b = 0; b < nbatch; b++) {
            CU &u = cus[b % nk];
            const size_t i = b / nk;
            const idx_h *tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(SZ_TBI));
            const idx_h *tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(SZ_TBI));
            const uint8_t *tb = u.tb.map<uint8_t *>() + i * align4k(SZ_TB);
            for (int j = 0; j < NB && b * NB + j < npairs; j++) {
                if (!admit[b * NB + j]) { fo << (b * NB + j) << " 9 -1 -1 1 X\n"; continue; }
                std::string st; bool full = true;
                for (int k = 0; k < TBL; k++) {
                    const int v = tb[(size_t)k * NB + j] & 7;
                    st += char('0' + v);
                    if (v == 4) null_steps++;
                    if (v == 0) { full = false; break; }
                }
                if (full) full_lines++;
                fo << (b * NB + j) << " 0 " << tbi[j] << ' ' << tbj[j] << ' ' << (full ? 1 : 0) << ' ' << st << '\n';
            }
        }
    }
    // ---- timed runs
    std::vector<double> t_kern, t_e2e;
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); run_pass(false, 0, &spread_kernel); auto b = clk::now();
        t_kern.push_back(secs(a, b));
    }
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); sync_in(); run_all(); sync_out(); auto b = clk::now();
        t_e2e.push_back(secs(a, b));
    }
    // ---- optional sustained phase for power measurement (kernel-only loop for `duration` seconds)
    double dur_s = 0, dur_start = 0, dur_end = 0;
    long dur_passes = 0, dur_batches = 0;
    if (duration > 0) {
        dur_start = wall();
        auto a = clk::now();
        if (stream) dur_batches = run_pass(true, duration, nullptr);
        else while (secs(a, clk::now()) < duration) { run_all(); dur_passes++; }
        dur_s = secs(a, clk::now());
        dur_end = wall();
    }
    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    const double tk = med(t_kern), te = med(t_e2e);
    double cells = 0, cells_band = 0;
    for (size_t p = 0; p < pairs.size(); p++) {
        if (!admit[p]) continue;
        const long Q = pairs[p].first.size(), R = pairs[p].second.size();
        cells += (double)Q * R;
        for (long r = 0; r < Q; r++) cells_band += std::max(0L, std::min(R, r + (long)BANDWIDTH) - std::max(0L, r - (long)BANDWIDTH));
    }
    std::printf("{\"kernel\": \"banding_global_two_piece_affine\", \"bandwidth\": %d, \"packed\": \"%s\", \"penalties\": [%d, %d, %d, %d, %d, %d],\n",
                BANDWIDTH, packed.c_str(), match, mismatch, open, extend, lopen, lext);
    std::printf(" \"host\": \"host_tpb_evloop\", \"mode\": \"%s\", \"pin\": \"%s\", \"stream\": %d, \"inadmissible\": %ld,\n", mode.c_str(), pin.c_str(), stream, n_inadm);
    std::printf(" \"cells_band\": %.0f, \"cells_full\": %.0f,\n", cells_band, cells);
    if (idle_wait > 0) std::printf(" \"idle_wait_s\": %d, \"idle_start_epoch\": %.3f, \"idle_end_epoch\": %.3f,\n", idle_wait, idle_start, idle_end);
    std::printf(" \"pairs\": %d, \"batches\": %d, \"nk\": %d, \"nb\": %d, \"inflight\": %d, \"reps\": %d,"
                " \"host_null_steps\": %ld, \"host_full_lines\": %ld,\n", npairs, nbatch, nk, NB, inflight, reps, null_steps, full_lines);
    std::printf(" \"kernel_s\": [");
    for (size_t i = 0; i < t_kern.size(); i++) std::printf("%s%.6f", i ? ", " : "", t_kern[i]);
    std::printf("], \"e2e_s\": [");
    for (size_t i = 0; i < t_e2e.size(); i++) std::printf("%s%.6f", i ? ", " : "", t_e2e[i]);
    std::printf("], \"cu_spread_kernel_s\": [");
    for (size_t i = 0; i < spread_kernel.size(); i++) std::printf("%s%.4f", i ? ", " : "", spread_kernel[i]);
    std::printf("],\n \"kernel_median_s\": %.6f, \"e2e_median_s\": %.6f,\n", tk, te);
    if (duration > 0) {
        // streaming: pairs = completed batches x NB (NB1 builds have no padding; NB>1 counts padded slots too)
        const double done_pairs = stream ? (double)dur_batches * NB : (double)dur_passes * npairs;
        std::printf(" \"sustain_s\": %.3f, \"sustain_passes\": %ld, \"sustain_batches\": %ld, \"sustain_aligns_per_s\": %.1f, \"sustain_start_epoch\": %.3f, \"sustain_end_epoch\": %.3f,\n",
                    dur_s, dur_passes, dur_batches, done_pairs / dur_s, dur_start, dur_end);
        std::printf(" \"gcups_band_sustain\": %.4f, \"gcups_full_sustain\": %.4f,\n",
                    done_pairs / dur_s * cells_band / npairs / 1e9, done_pairs / dur_s * cells / npairs / 1e9);
    }
    std::printf(" \"gcups_band_kernel\": %.4f, \"gcups_full_kernel\": %.4f,\n", cells_band / tk / 1e9, cells / tk / 1e9);
    std::printf(" \"aligns_per_s_kernel\": %.1f, \"aligns_per_s_e2e\": %.1f, \"gcups_kernel\": %.4f, \"gcups_e2e\": %.4f}\n",
                npairs / tk, npairs / te, cells / tk / 1e9, cells / te / 1e9);
    return 0;
}
