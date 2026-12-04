// host_swg_score_kb.cpp (2026-11-12, notes/swg_score/NOTES.md): XRT host for the score-only SWG kernel (dphls_swg_score,
// -DFAST_SCORE -DFAST_IO [-DFAST_KB]). Based on host/host_kern_lp_overlap_idle_kb.cpp (same event loop, input packing,
// KB layout, --idle-wait, --duration, JSON keys), without traceback output / fallback machinery:
//   kernel args: 0 querys, 1 references (FAST_IO block-major bytes), 2 query_lengths, 3 reference_lengths (int32),
//   4 penalties (5 x int16: open, extend, mismatch, match, linear_gap), 5 results, 6 n_kb (FAST_KB only).
//   results: per pair one 64-bit word {15:0 score (int16), 31:16 end i, 47:32 end j}, 8 pairs per 64-B beat,
//   ceil(NB/8) beats per hardware batch; one call = kb hardware batches packed back to back (FAST_KB).
// Output file: "<id> <score> <i> <j>" per pair (notes/swg_score/score_check.py).
// Build: scripts/build_host_swg_score_kb.sh <NB> <LEN> -> host/bin/host_swg_score_kb_nb<NB>_L<LEN>
// Usage: --xclbin X --pairs P --out O --nk NK [--kb K] [--inflight N] [--reps R] [--duration S] [--idle-wait S]
//        [--pin CPU] [--match --mismatch --open --extend] [--bdf BDF]
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>

#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifndef MAX_QUERY_LENGTH
#error "define MAX_QUERY_LENGTH/MAX_REFERENCE_LENGTH/N_BLOCKS"
#endif
static const int QL = MAX_QUERY_LENGTH, RL = MAX_REFERENCE_LENGTH, NB = N_BLOCKS;
static const int SC_PER_BEAT = 8, SC_BEATS = (NB + SC_PER_BEAT - 1) / SC_PER_BEAT;

static size_t align64(size_t x) { return (x + 63) & ~size_t(63); }  // 64-B sub-buffer stride
static uint8_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }
using clk = std::chrono::high_resolution_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }

typedef int32_t idx_h;      // kernel idx_t = int under LONG_TILE
static const int NPEN = 5;  // open, extend, mismatch, match, linear_gap
static const size_t SZ_Q = (size_t)QL * NB, SZ_R = (size_t)RL * NB, SZ_LEN = sizeof(idx_h) * NB, SZ_PEN = 2 * NPEN * NB,
                    SZ_RES = (size_t)64 * SC_BEATS;

struct CU {
    xrt::kernel k;
    xrt::bo q, r, ql, rl, pen, res;
    std::vector<int> batches;
    std::vector<xrt::bo> sq, sr, sql, srl, spen, sres;
    std::vector<xrt::run> slots;
};

int main(int argc, char **argv) {
    std::string xclbin, pairs_path, out_path, bdf = "0000:02:00.1";
    int pin = -1, idle_wait = 0, nk = 1, kb = 1, inflight = 4, reps = 5, duration = 0;
    int match = 2, mismatch = -3, open = -2, extend = -1;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto nx = [&]() { if (i + 1 >= argc) { std::cerr << "missing value for " << a << "\n"; std::exit(2); } return std::string(argv[++i]); };
        if (a == "--xclbin") xclbin = nx();
        else if (a == "--pairs") pairs_path = nx();
        else if (a == "--out") out_path = nx();
        else if (a == "--nk") nk = std::stoi(nx());
        else if (a == "--kb") kb = std::stoi(nx());
        else if (a == "--inflight") inflight = std::stoi(nx());
        else if (a == "--reps") reps = std::stoi(nx());
        else if (a == "--bdf") bdf = nx();
        else if (a == "--duration") duration = std::stoi(nx());
        else if (a == "--match") match = std::stoi(nx());
        else if (a == "--mismatch") mismatch = std::stoi(nx());
        else if (a == "--open") open = std::stoi(nx());
        else if (a == "--extend") extend = std::stoi(nx());
        else if (a == "--pin") pin = std::stoi(nx());
        else if (a == "--idle-wait") idle_wait = std::stoi(nx());
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
#ifndef FAST_KB
    if (kb != 1) { std::cerr << "--kb needs a host built with -DFAST_KB\n"; return 2; }
#endif
    if (kb < 1) kb = 1;
    if (inflight < 1) inflight = 1;
    if (reps < 1) reps = 1;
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
    // one host batch = one kernel call = kb hardware batches of NB pairs, packed back to back (FAST_KB)
    const int npairs = pairs.size(), nhb = (npairs + NB - 1) / NB, nbatch = (nhb + kb - 1) / kb;
    const size_t CQ = SZ_Q * kb, CR = SZ_R * kb, CLEN = SZ_LEN * kb, CPEN = SZ_PEN * kb, CRES = SZ_RES * kb;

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
        auto mk = [&](size_t per, int arg) { return xrt::bo(dev, std::max<size_t>(1, nb) * align64(per), u.k.group_id(arg)); };
        u.q = mk(CQ, 0); u.r = mk(CR, 1); u.ql = mk(CLEN, 2); u.rl = mk(CLEN, 3); u.pen = mk(CPEN, 4); u.res = mk(CRES, 5);
        auto *pq = u.q.map<uint8_t *>(); auto *pr = u.r.map<uint8_t *>();
        auto *pql = u.ql.map<uint8_t *>(); auto *prl = u.rl.map<uint8_t *>(); auto *ppen = u.pen.map<uint8_t *>();
        std::memset(u.res.map<uint8_t *>(), 0xff, std::max<size_t>(1, nb) * align64(CRES));
        for (size_t i = 0; i < nb; i++) {
            const int b = u.batches[i];
            uint8_t *bq0 = pq + i * align64(CQ), *br0 = pr + i * align64(CR);
            idx_h *bql0 = (idx_h *)(pql + i * align64(CLEN)), *brl0 = (idx_h *)(prl + i * align64(CLEN));
            int16_t *bpen0 = (int16_t *)(ppen + i * align64(CPEN));
            std::memset(bq0, 0, CQ); std::memset(br0, 0, CR);
            for (int h = 0; h < kb; h++) {
                const int hb = b * kb + h;
                uint8_t *bq = bq0 + (size_t)h * SZ_Q, *br = br0 + (size_t)h * SZ_R;
                idx_h *bql = bql0 + (size_t)h * NB, *brl = brl0 + (size_t)h * NB;
                int16_t *bpen = bpen0 + (size_t)h * NPEN * NB;
                for (int j = 0; j < NB; j++) {
                    const int p = std::min(hb * NB + j, npairs - 1);  // pad the last call with valid pairs
                    const auto &qs = pairs[p].first, &rs = pairs[p].second;
                    for (size_t x = 0; x < qs.size(); x++) bq[(size_t)j * QL + x] = b2n(qs[x]);  // block-major
                    for (size_t x = 0; x < rs.size(); x++) br[(size_t)j * RL + x] = b2n(rs[x]);
                    bql[j] = qs.size(); brl[j] = rs.size();
                    bpen[5 * j + 0] = open; bpen[5 * j + 1] = extend; bpen[5 * j + 2] = mismatch;
                    bpen[5 * j + 3] = match; bpen[5 * j + 4] = 0;
                }
            }
            auto sub = [&](xrt::bo &p, size_t per) { return xrt::bo(p, per, i * align64(per)); };
            u.sq.push_back(sub(u.q, CQ)); u.sr.push_back(sub(u.r, CR)); u.sql.push_back(sub(u.ql, CLEN));
            u.srl.push_back(sub(u.rl, CLEN)); u.spen.push_back(sub(u.pen, CPEN)); u.sres.push_back(sub(u.res, CRES));
        }
        const int ns = (int)std::max<size_t>(1, std::min<size_t>(inflight, std::max<size_t>(1, nb)));
        for (int s = 0; s < ns; s++) u.slots.emplace_back(u.k);
    }
    auto sync_in = [&]() { for (auto &u : cus) for (auto *bo : {&u.q, &u.r, &u.ql, &u.rl, &u.pen}) bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); };
    auto sync_out = [&]() { for (auto &u : cus) u.res.sync(XCL_BO_SYNC_BO_FROM_DEVICE); };
    if (pin >= 0) {
        cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(pin, &cs);
        if (pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs) != 0) std::fprintf(stderr, "WARNING: pin %d failed\n", pin);
    }
    auto start_slot = [kb](CU &u, int s, size_t i) {
        xrt::run &r = u.slots[s];
        r.set_arg(0, u.sq[i]); r.set_arg(1, u.sr[i]); r.set_arg(2, u.sql[i]); r.set_arg(3, u.srl[i]);
        r.set_arg(4, u.spen[i]); r.set_arg(5, u.sres[i]);
#ifdef FAST_KB
        r.set_arg(6, kb);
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
        std::fflush(stderr);
        std::_Exit(5);
    };
    // one pass over every CU's call list (event loop: each CU keeps `inflight` runs queued, completes in order)
    auto run_pass = [&]() {
        std::vector<double> cu_done(nk, 0.0);
        const auto t0 = clk::now();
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
                    if (st == ERT_CMD_STATE_COMPLETED) { freel[c].push_back(q[c].front()); q[c].pop_front(); prog = true; }
                    else if (fatal_state(st)) die("run failed", c, st);
                    else break;
                }
                while (!freel[c].empty() && nxt[c] < nb) {
                    const int s = freel[c].back(); freel[c].pop_back();
                    start_slot(u, s, nxt[c]); nxt[c]++; q[c].push_back(s); prog = true;
                }
                if (q[c].empty() && nxt[c] >= nb) { fin[c] = 1; live--; cu_done[c] = secs(t0, clk::now()); }
            }
            if (prog) last_progress = clk::now();
            else if (secs(last_progress, clk::now()) > 20.0) die("no completion for 20 s", -1, -1);
        }
        if (std::getenv("HOST_CU_TIMES")) {
            std::fprintf(stderr, "cu_done_s");
            for (int c = 0; c < nk; c++) std::fprintf(stderr, " %.4f", cu_done[c]);
            std::fprintf(stderr, "\n");
        }
    };

    sync_in();
    for (auto &u : cus) u.res.sync(XCL_BO_SYNC_BO_TO_DEVICE);  // all-ones marker: words the kernel never wrote stay ~0
    double idle_start = 0, idle_end = 0;
    auto wall = []() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };
    if (idle_wait > 0) {  // xclbin loaded, BOs synced, CUs idle
        idle_start = wall();
        std::this_thread::sleep_for(std::chrono::seconds(idle_wait));
        idle_end = wall();
    }
    run_pass();  // warm-up + correctness pass
    sync_out();
    long untouched = 0;
    {
        std::ofstream fo(out_path);
        for (int b = 0; b < nbatch; b++) {
            CU &u = cus[b % nk];
            const size_t i = b / nk;
            const uint8_t *base = u.res.map<uint8_t *>() + i * align64(CRES);
            for (int h = 0; h < kb; h++)
                for (int j = 0; j < NB; j++) {
                    const long id = (long)(b * kb + h) * NB + j;
                    if (id >= npairs) break;
                    uint64_t w;
                    std::memcpy(&w, base + (size_t)h * SZ_RES + (size_t)(j / SC_PER_BEAT) * 64 + (size_t)(j % SC_PER_BEAT) * 8, 8);
                    if (w == ~uint64_t(0)) untouched++;
                    const int sc = (int16_t)(w & 0xffff), ti = (int16_t)((w >> 16) & 0xffff), tj = (int16_t)((w >> 32) & 0xffff);
                    fo << id << ' ' << sc << ' ' << ti << ' ' << tj << '\n';
                }
        }
    }
    std::vector<double> t_kern, t_e2e;
    for (int r = 0; r < reps; r++) { auto a = clk::now(); run_pass(); t_kern.push_back(secs(a, clk::now())); }
    for (int r = 0; r < reps; r++) { auto a = clk::now(); sync_in(); run_pass(); sync_out(); t_e2e.push_back(secs(a, clk::now())); }
    double dur_s = 0, dur_start = 0, dur_end = 0;
    long dur_passes = 0;
    if (duration > 0) {
        dur_start = wall();
        auto a = clk::now();
        while (secs(a, clk::now()) < duration) { run_pass(); dur_passes++; }
        dur_s = secs(a, clk::now());
        dur_end = wall();
    }
    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    const double tk = med(t_kern), te = med(t_e2e);
    double cells = 0;
    for (auto &p : pairs) cells += (double)p.first.size() * p.second.size();
    auto plist = [](const char *k, const std::vector<double> &v) {
        std::printf("\"%s\": [", k);
        for (size_t i = 0; i < v.size(); i++) std::printf("%s%.6f", i ? ", " : "", v[i]);
        std::printf("]");
    };
    std::printf("{\"kernel\": \"local_affine_score_only\", \"penalties\": [%d, %d, %d, %d],\n", match, mismatch, open, extend);
    if (idle_wait > 0) std::printf(" \"idle_wait_s\": %d, \"idle_start_epoch\": %.3f, \"idle_end_epoch\": %.3f,\n", idle_wait, idle_start, idle_end);
    std::printf(" \"host\": \"host_swg_score_kb\", \"pin\": %d, \"untouched_result_words\": %ld,\n", pin, untouched);
    std::printf(" \"pairs\": %d, \"batches\": %d, \"kb\": %d, \"nk\": %d, \"nb\": %d, \"inflight\": %d, \"reps\": %d,\n", npairs, nbatch, kb, nk, NB, inflight, reps);
    std::printf(" "); plist("kernel_s", t_kern); std::printf(", "); plist("e2e_s", t_e2e); std::printf(",\n");
    std::printf(" \"kernel_median_s\": %.6f, \"e2e_median_s\": %.6f,\n", tk, te);
    if (duration > 0)
        std::printf(" \"sustain_s\": %.3f, \"sustain_passes\": %ld, \"sustain_aligns_per_s\": %.1f, \"sustain_start_epoch\": %.3f, \"sustain_end_epoch\": %.3f,\n",
                    dur_s, dur_passes, dur_passes * (double)npairs / dur_s, dur_start, dur_end);
    std::printf(" \"aligns_per_s_kernel\": %.1f, \"aligns_per_s_e2e\": %.1f, \"gcups_kernel\": %.4f, \"gcups_e2e\": %.4f}\n",
                npairs / tk, npairs / te, cells / tk / 1e9, cells / te / 1e9);
    return untouched ? 6 : 0;
}
