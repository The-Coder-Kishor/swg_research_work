// host_kern_lp_overlap_idle_kb.cpp (2026-11-12, notes/swg_fast/NOTES.md): copy of host/host_kern_lp_overlap_idle.cpp plus
//   --kb K for FAST_KB kernels (dphls_swg_fast; build with -DFAST_KB, FAST_IO block-major input): one kernel call = K hardware
//   batches of NB pairs packed back to back in every buffer (no padding between batches), n_kb = K passed as arg 8; the
//   last call is padded with valid pairs. Without -DFAST_KB only --kb 1 is accepted (then identical to the old host).
//   Build: scripts/build_host_kern_lp_overlap_idle_kb.sh <NB> <LEN> -> host/bin/host_galp_ovl_idle_kb_nb<NB>_L<LEN>_lt
// --- original header:
// host_kern_lp_overlap_idle.cpp (2026-10-16): copy of host/host_kern_lp_overlap.cpp, unchanged except --idle-wait S
//   (as host/host_gl_fast_evloop.cpp): after the xclbin is loaded and the inputs are synced, sleep S seconds before the
//   first kernel run (board power with this xclbin loaded, CUs idle); JSON idle_wait_s / idle_start_epoch / idle_end_epoch.
//   Build: scripts/build_host_kern_lp_overlap_idle.sh <NB> <LEN> -> host/bin/host_galp_ovl_idle_nb<NB>_L<LEN>_lt
// XRT host for the LP-affine kernel (dphls_lp_affine, -DTB_LP=1; ga_*_lp* builds) with the Z-overflow CPU fallback
// OVERLAPPED with the kernel batches. Copy of host/host_kern_lp.cpp (same input packing, sentinel rule, bit-exact
// fallback host/affine_fallback.h, merged --out file, --ovf-out, --fb-verify, JSON keys) with a different run loop:
//   * One issuing thread (event loop, as host/host_tp_evloop.cpp): each CU owns `--inflight` reusable xrt::run objects;
//     the thread polls the oldest outstanding run of every CU with the non-blocking run.state() and restarts a slot as
//     soon as it completes (a CU completes in issue order, so the completed runs of a CU are always a prefix).
//   * Overlap ("--overlap" passes): every `--scan-window` completed runs of a CU (and at the CU's end) the thread syncs
//     only that range of the CU's tb_i/tb_j buffers (ranged xrt::bo::sync, 4 B per pair), finds sentinels
//     (tb_i = tb_j = -1) and hands their pair ids to a persistent pool of `--fb-threads` CPU workers, which recompute
//     them while the card keeps running. The pass ends when every CU is done and the pool is idle.
//   * The correctness pass is an overlap pass; its in-flight sentinel set is cross-checked against a full scan of the
//     synced outputs (JSON overlap_detect_mismatch), and the merged output uses the fallback lines computed in-flight.
//   * --pin CPU: issuing thread pinned to that CPU (after device setup); fallback workers get the process mask minus it.
// Timing (all kernel-resident, inputs synced once):
//   kernel_s / aligns_per_s_kernel: plain passes, no detection (as host_kern_lp.cpp);
//   fallback_s: serial recompute of all flagged pairs on the pool (as host_kern_lp.cpp); aligns_per_s_kernel_incl_fallback
//     = pairs / (kernel + fallback) = the serialized host; aligns_per_s_kernel_overlap_fallback = pairs/max() (bound);
//   overlap_s / aligns_per_s_overlap_measured: measured passes with in-flight detection + overlapped fallback;
//   --duration S: sustained loop of OVERLAP passes (sustain_aligns_per_s includes the fallback).
// Build (on node08): scripts/build_host_kern_lp_overlap.sh <NB> <LEN> -> host/bin/host_galp_ovl_nb<NB>_L<LEN>_lt
// Usage: as host_kern_lp.cpp plus [--pin CPU] [--scan-window W (16)] [--fb-threads T (hardware_concurrency - 2)]
#ifndef KERN_AFFINE
#define KERN_AFFINE
#endif
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>

#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "affine_fallback.h"

#ifndef MAX_QUERY_LENGTH
#error "define MAX_QUERY_LENGTH/MAX_REFERENCE_LENGTH/N_BLOCKS"
#endif
#ifndef LONG_TILE
#error "host_kern_lp_overlap supports LONG_TILE builds only"
#endif
static const int QL = MAX_QUERY_LENGTH, RL = MAX_REFERENCE_LENGTH, NB = N_BLOCKS, TBL = QL + RL;
static const int INT_FRAC_BITS = TYPE_FRAC_BITS;  // fraction bits of type_t (ap_fixed<W,I>: W-I)

static size_t align4k(size_t x) { return (x + 63) & ~size_t(63); }  // 64-B sub-buffer stride (see host_kern_lp.cpp)
static uint8_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }
using clk = std::chrono::high_resolution_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }

typedef int32_t idx_h;  // kernel idx_t = int under LONG_TILE
static const int NPEN = 5;  // open, extend, mismatch, match, linear_gap
static const size_t SZ_Q = (size_t)QL * NB, SZ_R = (size_t)RL * NB, SZ_LEN = sizeof(idx_h) * NB, SZ_PEN = 2 * NPEN * NB,
                    SZ_TBI = sizeof(idx_h) * NB, SZ_TB = (size_t)TBL * NB;

struct CU {
    xrt::kernel k;
    xrt::bo q, r, ql, rl, pen, tbi, tbj, tb;
    std::vector<int> batches;
    std::vector<xrt::bo> sq, sr, sql, srl, spen, stbi, stbj, stb;
    std::vector<xrt::run> slots;
};

// Persistent fallback pool: submit(pair id) -> worker computes the kernel-format line into out[id].
struct FbPool {
    std::mutex m;
    std::condition_variable cv, idle_cv;
    std::deque<int> q;
    int busy = 0;
    bool quit = false;
    std::vector<std::thread> th;
    void submit(int id) { { std::lock_guard<std::mutex> l(m); q.push_back(id); } cv.notify_one(); }
    void wait_idle() { std::unique_lock<std::mutex> l(m); idle_cv.wait(l, [&] { return q.empty() && busy == 0; }); }
    template <class F> void start(int n, F work, const cpu_set_t *mask) {
        for (int t = 0; t < n; t++)
            th.emplace_back([this, work, mask]() {
                if (mask) pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), mask);
                std::vector<uint8_t> P, qv, rv;
                while (true) {
                    int id;
                    {
                        std::unique_lock<std::mutex> l(m);
                        cv.wait(l, [&] { return quit || !q.empty(); });
                        if (quit && q.empty()) return;
                        id = q.front(); q.pop_front(); busy++;
                    }
                    work(id, P, qv, rv);
                    {
                        std::lock_guard<std::mutex> l(m);
                        busy--;
                        if (q.empty() && busy == 0) idle_cv.notify_all();
                    }
                }
            });
    }
    void stop() { { std::lock_guard<std::mutex> l(m); quit = true; } cv.notify_all(); for (auto &t : th) t.join(); }
};

int main(int argc, char **argv) {
    std::string xclbin, pairs_path, out_path, ovf_out, bdf = "0000:02:00.1";
    int fb_threads = (int)std::max(1u, std::thread::hardware_concurrency() > 2 ? std::thread::hardware_concurrency() - 2 : 1u);
    int fb_verify = 0, pin = -1, scan_w = 16, idle_wait = 0;
    int nk = 1, kb = 1, inflight = 4, reps = 5, duration = 0, match = 2, mismatch = -3, open = -2, extend = -1;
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
        else if (a == "--fb-threads") fb_threads = std::max(1, std::stoi(nx()));
        else if (a == "--fb-verify") fb_verify = std::stoi(nx());
        else if (a == "--ovf-out") ovf_out = nx();
        else if (a == "--pin") pin = std::stoi(nx());
        else if (a == "--idle-wait") idle_wait = std::stoi(nx());
        else if (a == "--scan-window") scan_w = std::max(1, std::stoi(nx()));
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
#ifdef SWG_FIXED_SC
    // [swg_lfix] fixed-scoring SWG-long bitstream (dphls_swg_ms_fix): the fill has the scoring compiled in, so refuse
    // any other scoring before the pairs or the device are touched (inert for every host built without the define)
    if (match != SWG_FM || mismatch != SWG_FX || open != SWG_FO || extend != SWG_FE) {
        std::fprintf(stderr, "SWGF_REFUSED: scoring %d/%d/%d/%d, this host / bitstream is compiled for %d/%d/%d/%d\n",
                     match, mismatch, open, extend, SWG_FM, SWG_FX, SWG_FO, SWG_FE);
        return 2;
    }
#endif
#ifndef FAST_KB
    if (kb != 1) { std::cerr << "--kb needs a host built with -DFAST_KB\n"; return 2; }
#endif
#if defined(FAST_KB) && !defined(FAST_IO_BLOCKMAJOR)
#error "FAST_KB kernels read FAST_IO block-major input: build with -DFAST_IO_BLOCKMAJOR"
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
    // one host "batch" = one kernel call = kb hardware batches of NB pairs, packed back to back (FAST_KB)
    const int npairs = pairs.size(), nhb = (npairs + NB - 1) / NB, nbatch = (nhb + kb - 1) / kb;
    const size_t CQ = SZ_Q * kb, CR = SZ_R * kb, CLEN = SZ_LEN * kb, CPEN = SZ_PEN * kb, CTBI = SZ_TBI * kb, CTB = SZ_TB * kb;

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
            uint8_t *bq0 = pq + i * align4k(CQ), *br0 = pr + i * align4k(CR);
            idx_h *bql0 = (idx_h *)(pql + i * align4k(CLEN)), *brl0 = (idx_h *)(prl + i * align4k(CLEN));
            int16_t *bpen0 = (int16_t *)(ppen + i * align4k(CPEN));
            std::memset(bq0, 0, CQ); std::memset(br0, 0, CR);
            for (int h = 0; h < kb; h++) {
            const int hb = b * kb + h;  // hardware batch h of this call: pairs hb*NB .. hb*NB+NB-1
            uint8_t *bq = bq0 + (size_t)h * SZ_Q, *br = br0 + (size_t)h * SZ_R;
            idx_h *bql = bql0 + (size_t)h * NB, *brl = brl0 + (size_t)h * NB;
            int16_t *bpen = bpen0 + (size_t)h * NPEN * NB;
            for (int j = 0; j < NB; j++) {
                const int p = std::min(hb * NB + j, npairs - 1);  // pad the last call with valid pairs
                const auto &qs = pairs[p].first, &rs = pairs[p].second;
#ifdef FAST_IO_BLOCKMAJOR
                // FAST_IO kernels read block-major [NB][L] input (equal to the stock [L][NB] only at NB1).
                for (size_t x = 0; x < qs.size(); x++) bq[(size_t)j * QL + x] = b2n(qs[x]);
                for (size_t x = 0; x < rs.size(); x++) br[(size_t)j * RL + x] = b2n(rs[x]);
#else
                for (size_t x = 0; x < qs.size(); x++) bq[x * NB + j] = b2n(qs[x]);
                for (size_t x = 0; x < rs.size(); x++) br[x * NB + j] = b2n(rs[x]);
#endif
                bql[j] = qs.size(); brl[j] = rs.size();
                bpen[5 * j + 0] = enc_pen(open); bpen[5 * j + 1] = enc_pen(extend); bpen[5 * j + 2] = enc_pen(mismatch);
                bpen[5 * j + 3] = enc_pen(match); bpen[5 * j + 4] = enc_pen(0);  // linear_gap unused (tb sets 0)
            }
            }  // h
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

    // ---- fallback machinery (bit-exact affine_ref port), as host_kern_lp.cpp
    AffinePen fpen;
    fpen.match = match; fpen.mismatch = mismatch; fpen.open = open; fpen.extend = extend;
    fpen.ib = 16 - INT_FRAC_BITS;  // LONG_TILE: ap_fixed<16,16>
    fpen.ninf = fpen.ib >= 16 ? -30000 : -1024;
    std::vector<double> fb_ms(npairs, 0.0);
    std::vector<std::string> fb_line(npairs);  // written by pool workers (distinct ids per pass)
    auto fb_work = [&](int id, std::vector<uint8_t> &P, std::vector<uint8_t> &qv, std::vector<uint8_t> &rv) {
        auto a0 = clk::now();
        const auto &qs = pairs[id].first, &rs = pairs[id].second;
        qv.resize(qs.size()); rv.resize(rs.size());
        for (size_t x = 0; x < qs.size(); x++) qv[x] = b2n(qs[x]);
        for (size_t x = 0; x < rs.size(); x++) rv[x] = b2n(rs[x]);
        fb_line[id] = affine_fallback_fields(qv.data(), qv.size(), rv.data(), rv.size(), fpen, TBL, P);
        fb_ms[id] = secs(a0, clk::now()) * 1e3;
    };
    cpu_set_t fb_mask;
    sched_getaffinity(0, sizeof(fb_mask), &fb_mask);
    if (pin >= 0) CPU_CLR(pin, &fb_mask);
    FbPool pool;
    pool.start(fb_threads, fb_work, &fb_mask);
    if (pin >= 0) {  // issuing (main) thread: pinned now, after device/kernels/BOs/runs/pool exist
        cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(pin, &cs);
        if (pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs) != 0) std::fprintf(stderr, "WARNING: pin %d failed\n", pin);
    }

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
    // One pass over every CU's batch list. overlap: in-flight sentinel scan + fallback submit; flagged ids -> *found.
    auto run_pass = [&](bool overlap, std::vector<int> *found, double *t_kernel_done) {
        std::vector<double> cu_done(nk, 0.0);
        const auto t0 = clk::now();
        std::vector<std::deque<int>> q(nk);
        std::vector<std::vector<int>> freel(nk);
        std::vector<size_t> nxt(nk, 0), ndone(nk, 0), nchk(nk, 0);
        for (int c = 0; c < nk; c++) for (int s = (int)cus[c].slots.size() - 1; s >= 0; s--) freel[c].push_back(s);
        int live = nk;
        std::vector<char> fin(nk, 0);
        auto last_progress = clk::now();
        auto scan = [&](int c) {  // completed batches [nchk, ndone) of CU c
            CU &u = cus[c];
            const size_t i0 = nchk[c], i1 = ndone[c];
            if (i1 <= i0) return;
            const size_t off = i0 * align4k(CTBI), len = (i1 - i0) * align4k(CTBI);
            u.tbi.sync(XCL_BO_SYNC_BO_FROM_DEVICE, len, off);
            u.tbj.sync(XCL_BO_SYNC_BO_FROM_DEVICE, len, off);
            const uint8_t *pi = u.tbi.map<uint8_t *>(), *pj = u.tbj.map<uint8_t *>();
            for (size_t i = i0; i < i1; i++) {
                const idx_h *ti = (const idx_h *)(pi + i * align4k(CTBI)), *tj = (const idx_h *)(pj + i * align4k(CTBI));
                const int b = u.batches[i];
                for (int x = 0; x < kb * NB && (b * kb) * NB + x < npairs; x++)
                    if (ti[x] < 0 && tj[x] < 0) {
                        pool.submit((b * kb) * NB + x);
                        if (found) found->push_back((b * kb) * NB + x);
                    }
            }
            nchk[c] = i1;
        };
        while (live > 0) {
            bool prog = false;
            for (int c = 0; c < nk; c++) {
                if (fin[c]) continue;
                CU &u = cus[c];
                const size_t nb = u.batches.size();
                while (!q[c].empty()) {
                    const auto st = u.slots[q[c].front()].state();
                    if (st == ERT_CMD_STATE_COMPLETED) { freel[c].push_back(q[c].front()); q[c].pop_front(); ndone[c]++; prog = true; }
                    else if (fatal_state(st)) die("run failed", c, st);
                    else break;
                }
                while (!freel[c].empty() && nxt[c] < nb) {
                    const int s = freel[c].back(); freel[c].pop_back();
                    start_slot(u, s, nxt[c]); nxt[c]++; q[c].push_back(s); prog = true;
                }
                const bool cu_end = q[c].empty() && nxt[c] >= nb;
                if (overlap && (ndone[c] - nchk[c] >= (size_t)scan_w || (cu_end && ndone[c] > nchk[c]))) scan(c);
                if (cu_end) { fin[c] = 1; live--; cu_done[c] = secs(t0, clk::now()); }
            }
            if (prog) last_progress = clk::now();
            else if (secs(last_progress, clk::now()) > 20.0) die("no completion for 20 s", -1, -1);
        }
        if (t_kernel_done) *t_kernel_done = secs(t0, clk::now());
        if (overlap) pool.wait_idle();
        if (std::getenv("HOST_CU_TIMES")) {
            std::fprintf(stderr, "cu_done_s");
            for (int c = 0; c < nk; c++) std::fprintf(stderr, " %.4f", cu_done[c]);
            std::fprintf(stderr, "\n");
        }
    };

    // ---- warm-up + correctness pass (overlapped pipeline)
    sync_in();
    double idle_start = 0, idle_end = 0;
    if (idle_wait > 0) {  // idle window: xclbin loaded, BOs allocated and synced, no kernel run yet
        auto wall0 = []() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };
        idle_start = wall0();
        std::this_thread::sleep_for(std::chrono::seconds(idle_wait));
        idle_end = wall0();
    }
    std::vector<int> found;
    run_pass(true, &found, nullptr);
    sync_out();
    // ---- every-pass check (2026-11-25, as host_gl_fast_evloop): hardware records (end cell + path to its end marker)
    // of every e2e pass and of the sustained phase are compared with the warm-up's (oracle-checked by the card scripts).
    auto hw_lines = [&]() { std::vector<std::string> v(npairs);
        for (int b = 0; b < nbatch; b++) { CU &u = cus[b % nk]; const size_t i = b / nk;
            for (int h = 0; h < kb; h++) { const int hb = b * kb + h;
                const idx_h *tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(CTBI)) + (size_t)h * NB;
                const idx_h *tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(CTBI)) + (size_t)h * NB;
                const uint8_t *tb = u.tb.map<uint8_t *>() + i * align4k(CTB) + (size_t)h * SZ_TB;
                for (int j = 0; j < NB && hb * NB + j < npairs; j++) { std::string st = std::to_string(tbi[j]) + ' ' + std::to_string(tbj[j]) + ' ';
                    for (int k = 0; k < TBL; k++) { const int v2 = tb[(size_t)k * NB + j] & 7; st += char('0' + v2); if (v2 == 0) break; }
                    v[hb * NB + j] = st; } } }
        return v; };
    const std::vector<std::string> hw_ref = hw_lines();
    int verify_passes = 0, verify_bad = 0;
    auto vcheck = [&]() { verify_passes++; auto cur = hw_lines(); int nd = 0, first = -1;
        for (int x = 0; x < npairs; x++) if (cur[x] != hw_ref[x]) { nd++; if (first < 0) first = x; }
        if (nd) { verify_bad++; std::fprintf(stderr, "VERIFY pass %d: %d / %d records differ (first pair %d)\n  ref: %.120s\n  cur: %.120s\n",
            verify_passes, nd, npairs, first, hw_ref[first].c_str(), cur[first].c_str()); } };
    std::vector<std::string> lines(npairs);
    std::vector<int> ovf;
    long anomalies = 0;
    for (int b = 0; b < nbatch; b++) {
        CU &u = cus[b % nk];
        const size_t i = b / nk;
        for (int h = 0; h < kb; h++) {
        const int hb = b * kb + h;
        const idx_h *tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(CTBI)) + (size_t)h * NB;
        const idx_h *tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(CTBI)) + (size_t)h * NB;
        const uint8_t *tb = u.tb.map<uint8_t *>() + i * align4k(CTB) + (size_t)h * SZ_TB;
        for (int j = 0; j < NB && hb * NB + j < npairs; j++) {
            std::string st; bool full = true;
            for (int k = 0; k < TBL; k++) {
                const int v = tb[(size_t)k * NB + j] & 7;
                st += char('0' + v);
                if (v == 0) { full = false; break; }
            }
            const int id = hb * NB + j;
            lines[id] = std::to_string(tbi[j]) + ' ' + std::to_string(tbj[j]) + ' ' + (full ? "1 " : "0 ") + st;
            const bool si = tbi[j] < 0, sj = tbj[j] < 0;
            if (si != sj) anomalies++;
            if (si && sj) {
                if (st != "0") anomalies++;
                ovf.push_back(id);
            }
        }
        }  // h
    }
    std::vector<int> fs = found;
    std::sort(fs.begin(), fs.end());
    const long overlap_detect_mismatch = (fs == ovf) ? 0 : 1 + (long)std::abs((long)fs.size() - (long)ovf.size());
    if (overlap_detect_mismatch) std::fprintf(stderr, "WARNING: in-flight sentinel set (%zu) != full scan (%zu)\n", fs.size(), ovf.size());
    if (!ovf_out.empty()) {
        std::ofstream fv(ovf_out);
        for (int id : ovf) fv << id << ' ' << lines[id] << '\n';
    }
    long fb_missing = 0;
    for (int id : ovf) {  // merged output: the fallback line computed in flight
        if (fb_line[id].empty()) fb_missing++;
        else lines[id] = fb_line[id];
    }
    double fb_cpu_sum = 0, fb_cpu_max = 0;
    for (int id : ovf) { fb_cpu_sum += fb_ms[id]; fb_cpu_max = std::max(fb_cpu_max, fb_ms[id]); }
    // serial-fallback timing (as host_kern_lp.cpp: pool recompute of all flagged pairs, kernel idle)
    auto fallback_serial = [&](const std::vector<int> &ids) {
        auto t0 = clk::now();
        for (int id : ids) pool.submit(id);
        pool.wait_idle();
        return secs(t0, clk::now());
    };
    // optional in-situ identity check of the fallback against non-flagged hardware lines
    long fbv_n = 0, fbv_bad = 0;
    if (fb_verify > 0) {
        std::vector<int> ids;
        std::vector<char> isov(npairs, 0);
        for (int id : ovf) isov[id] = 1;
        for (int id = 0; id < npairs && (int)ids.size() < fb_verify; id++) if (!isov[id]) ids.push_back(id);
        fallback_serial(ids);
        for (int id : ids) {
            fbv_n++;
            if (fb_line[id] != lines[id]) {
                if (fbv_bad < 5) std::fprintf(stderr, "fb-verify MISMATCH id=%d\n  hw: %.120s\n  fb: %.120s\n", id, lines[id].c_str(), fb_line[id].c_str());
                fbv_bad++;
            }
        }
    }
    {
        std::ofstream fo(out_path);
        for (int id = 0; id < npairs; id++) fo << id << " 0 " << lines[id] << '\n';
    }
    // ---- timed runs
    std::vector<double> t_kern, t_e2e, t_ovl, t_ovl_k, t_fb;
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); run_pass(false, nullptr, nullptr); auto b = clk::now();
        t_kern.push_back(secs(a, b));
    }
    for (int r = 0; r < reps; r++) {
        double tk_in = 0;
        auto a = clk::now(); run_pass(true, nullptr, &tk_in); auto b = clk::now();
        t_ovl.push_back(secs(a, b)); t_ovl_k.push_back(tk_in);
    }
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); sync_in(); run_pass(false, nullptr, nullptr); sync_out(); auto b = clk::now();
        t_e2e.push_back(secs(a, b));
        vcheck();
    }
    for (int r = 0; r < 1 + reps && !ovf.empty(); r++) t_fb.push_back(fallback_serial(ovf));
    // ---- optional sustained phase (overlap passes: kernel + in-flight detection + overlapped fallback)
    double dur_s = 0, dur_start = 0, dur_end = 0;
    long dur_passes = 0;
    if (duration > 0) {
        auto wall = []() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };
        dur_start = wall();
        auto a = clk::now();
        while (secs(a, clk::now()) < duration) { run_pass(true, nullptr, nullptr); dur_passes++; }
        dur_s = secs(a, clk::now());
        dur_end = wall();
        sync_out(); vcheck();
    }
    pool.stop();
    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    const double tk = med(t_kern), te = med(t_e2e), tf = ovf.empty() ? 0.0 : med(t_fb), to = med(t_ovl), tok = med(t_ovl_k);
    double cells = 0;
    for (auto &p : pairs) cells += (double)p.first.size() * p.second.size();
    auto plist = [](const char *k, const std::vector<double> &v) {
        std::printf("\"%s\": [", k);
        for (size_t i = 0; i < v.size(); i++) std::printf("%s%.6f", i ? ", " : "", v[i]);
        std::printf("]");
    };
    std::printf("{\"kernel\": \"global_affine\", \"penalties\": [%d, %d, %d, %d],\n", match, mismatch, open, extend);
    if (idle_wait > 0) std::printf(" \"idle_wait_s\": %d, \"idle_start_epoch\": %.3f, \"idle_end_epoch\": %.3f,\n", idle_wait, idle_start, idle_end);
    std::printf(" \"host\": \"host_kern_lp_overlap_idle_kb\", \"pin\": %d, \"scan_window\": %d,\n", pin, scan_w);
    std::printf(" \"pairs\": %d, \"batches\": %d, \"kb\": %d, \"nk\": %d, \"nb\": %d, \"inflight\": %d, \"reps\": %d,\n", npairs, nbatch, kb, nk, NB, inflight, reps);
    std::printf(" \"verify_passes\": %d, \"verify_bad\": %d, \"verify_mode\": \"parsed\",\n", verify_passes, verify_bad);
    std::printf(" "); plist("kernel_s", t_kern); std::printf(", "); plist("e2e_s", t_e2e); std::printf(",\n ");
    plist("overlap_s", t_ovl); std::printf(", "); plist("overlap_kernel_part_s", t_ovl_k); std::printf(", ");
    plist("fallback_serial_s", t_fb); std::printf(",\n");
    std::printf(" \"kernel_median_s\": %.6f, \"e2e_median_s\": %.6f, \"overlap_median_s\": %.6f, \"overlap_kernel_part_median_s\": %.6f,\n", tk, te, to, tok);
    if (duration > 0)
        std::printf(" \"sustain_s\": %.3f, \"sustain_passes\": %ld, \"sustain_aligns_per_s\": %.1f, \"sustain_start_epoch\": %.3f, \"sustain_end_epoch\": %.3f, \"sustain_includes_fallback\": 1,\n",
                    dur_s, dur_passes, dur_passes * (double)npairs / dur_s, dur_start, dur_end);
    std::printf(" \"overflow_pairs\": %zu, \"overflow_rate\": %.6f, \"sentinel_anomalies\": %ld, \"overlap_detect_mismatch\": %ld, \"fb_missing\": %ld,"
                " \"fallback_threads\": %d, \"fallback_s\": %.6f,\n",
                ovf.size(), (double)ovf.size() / npairs, anomalies, overlap_detect_mismatch, fb_missing, fb_threads, tf);
    std::printf(" \"fallback_cpu_ms_mean\": %.3f, \"fallback_cpu_ms_max\": %.3f, \"fb_verify_pairs\": %ld, \"fb_verify_mismatches\": %ld,\n",
                ovf.empty() ? 0.0 : fb_cpu_sum / ovf.size(), fb_cpu_max, fbv_n, fbv_bad);
    std::printf(" \"aligns_per_s_kernel_incl_fallback\": %.1f, \"aligns_per_s_kernel_overlap_fallback\": %.1f, \"aligns_per_s_overlap_measured\": %.1f,\n",
                npairs / (tk + tf), npairs / std::max(tk, tf), npairs / to);
    std::printf(" \"aligns_per_s_kernel\": %.1f, \"aligns_per_s_e2e\": %.1f, \"gcups_kernel\": %.4f, \"gcups_e2e\": %.4f}\n",
                npairs / tk, npairs / te, cells / tk / 1e9, cells / te / 1e9);
    return 0;  // fb_verify_mismatches / overlap_detect_mismatch / fb_missing are reported in the JSON
}
