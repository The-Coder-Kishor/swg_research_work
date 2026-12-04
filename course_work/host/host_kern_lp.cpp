// XRT host for the LP-affine kernel (dphls_lp_affine, -DTB_LP=1; builds ga_*_lp*): copy of host/host_kern.cpp with
// KERN_AFFINE forced, plus the Z-overflow fallback that the LP store requires.
//   A block whose liveness-pruned traceback store exceeds its Z budget returns tb_i = tb_j = -1 and an empty stream
//   (AL_END at position 0). This host detects that sentinel and recomputes the pair on the CPU with
//   host/affine_fallback.h, a bit-exact port of tools/affine_ref.py (DP-HLS global_affine Gotoh + kernel tie rules +
//   r3 traceback FSM). The --out file is the MERGED result (kernel lines + recomputed lines) in the format of
//   host_kern.cpp: "<id> 0 <tb_i> <tb_j> <full> <stream>" -> tools/affine_ref.py check.
// Extra args: --fb-threads T (default: hardware_concurrency), --ovf-out F (raw kernel sentinel lines of the flagged
//   pairs, "<id> <raw line>"), --fb-verify N (also recompute the first N NON-flagged pairs on the CPU and compare with
//   the kernel line: in-situ fallback-vs-hardware identity check; not timed).
// JSON adds: overflow_pairs, overflow_rate, sentinel_anomalies (tb_i<0 xor tb_j<0, or sentinel with non-empty stream),
//   fallback_threads, fallback_s (median wall time of the recompute of all flagged pairs, over 1+reps repeats),
//   fallback_cpu_ms_mean/max (per pair, single thread), aligns_per_s_kernel_incl_fallback = pairs/(kernel_median_s +
//   fallback_s) (serialized: kernel then CPU), aligns_per_s_kernel_overlap_fallback = pairs/max(...) (perfect overlap
//   bound), fb_verify_pairs / fb_verify_mismatches.
// Build (on node08):  scripts/build_host_kern_lp.sh <NB> <LEN>  -> host/bin/host_galp_nb<NB>_L<LEN>_lt
// Usage: host_galp --xclbin X --pairs P --out O [--nk 1] [--inflight 4] [--reps 5] [--duration S]
//                  [--match 2 --mismatch -3 --open -2 --extend -1] [--fb-threads T] [--fb-verify N] [--ovf-out F]
#ifndef KERN_AFFINE
#define KERN_AFFINE
#endif
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <deque>
#include <thread>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "affine_fallback.h"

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

// Per-batch byte sizes (one kernel invocation = NB alignments)
#ifdef LONG_TILE
typedef int32_t idx_h;  // kernel idx_t = int under LONG_TILE (params.h)
#else
typedef int16_t idx_h;  // kernel idx_t = short
#endif
#ifdef KERN_AFFINE
static const int NPEN = 5;  // open, extend, mismatch, match, linear_gap
#else
static const int NPEN = 3;  // mismatch, match, linear_gap
#endif
static const size_t SZ_Q = (size_t)QL * NB, SZ_R = (size_t)RL * NB, SZ_LEN = sizeof(idx_h) * NB, SZ_PEN = 2 * NPEN * NB,
                    SZ_TBI = sizeof(idx_h) * NB, SZ_TB = (size_t)TBL * NB;

struct CU {
    xrt::kernel k;
    // one big BO per argument; each batch is a 4K-aligned slice (sub-buffer)
    xrt::bo q, r, ql, rl, pen, tbi, tbj, tb;
    std::vector<int> batches;  // global batch ids served by this CU
    std::vector<xrt::bo> sq, sr, sql, srl, spen, stbi, stbj, stb;
};

int main(int argc, char **argv) {
    std::string xclbin, pairs_path, out_path, ovf_out, bdf = "0000:02:00.1";
    int fb_threads = (int)std::max(1u, std::thread::hardware_concurrency()), fb_verify = 0;
    int nk = 1, inflight = 4, reps = 5, duration = 0, match = 2, mismatch = -3, gap = -1, open = -2, extend = -1;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto nx = [&]() { return std::string(argv[++i]); };
        if (a == "--xclbin") xclbin = nx();
        else if (a == "--pairs") pairs_path = nx();
        else if (a == "--out") out_path = nx();
        else if (a == "--nk") nk = std::stoi(nx());
        else if (a == "--inflight") inflight = std::stoi(nx());
        else if (a == "--reps") reps = std::stoi(nx());
        else if (a == "--bdf") bdf = nx();
        else if (a == "--duration") duration = std::stoi(nx());
        else if (a == "--match") match = std::stoi(nx());
        else if (a == "--mismatch") mismatch = std::stoi(nx());
        else if (a == "--gap") gap = std::stoi(nx());
        else if (a == "--open") open = std::stoi(nx());
        else if (a == "--extend") extend = std::stoi(nx());
        else if (a == "--fb-threads") fb_threads = std::max(1, std::stoi(nx()));
        else if (a == "--fb-verify") fb_verify = std::stoi(nx());
        else if (a == "--ovf-out") ovf_out = nx();
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
    // ---- load pairs
    std::vector<std::pair<std::string, std::string>> pairs;
    {
        std::ifstream f(pairs_path);
        std::string q, r;
        while (f >> q >> r) {
            if ((int)q.size() > QL || (int)r.size() > RL) { std::cerr << "pair too long\n"; return 2; }
            pairs.emplace_back(q, r);
        }
    }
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

    auto enc_pen = [&](int v) -> int16_t { return (int16_t)(v * (1 << INT_FRAC_BITS)); };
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
                const auto &qs = pairs[p].first, &rs = pairs[p].second;
                for (size_t x = 0; x < qs.size(); x++) bq[x * NB + j] = b2n(qs[x]);  // [pos][block]
                for (size_t x = 0; x < rs.size(); x++) br[x * NB + j] = b2n(rs[x]);
                bql[j] = qs.size(); brl[j] = rs.size();
#ifdef KERN_AFFINE
                bpen[5 * j + 0] = enc_pen(open); bpen[5 * j + 1] = enc_pen(extend); bpen[5 * j + 2] = enc_pen(mismatch);
                bpen[5 * j + 3] = enc_pen(match); bpen[5 * j + 4] = enc_pen(0);  // linear_gap unused (tb sets 0)
#else
                bpen[3 * j + 0] = enc_pen(mismatch); bpen[3 * j + 1] = enc_pen(match); bpen[3 * j + 2] = enc_pen(gap);
#endif
            }
            auto sub = [&](xrt::bo &p, size_t per) { return xrt::bo(p, per, i * align4k(per)); };
            u.sq.push_back(sub(u.q, SZ_Q)); u.sr.push_back(sub(u.r, SZ_R)); u.sql.push_back(sub(u.ql, SZ_LEN));
            u.srl.push_back(sub(u.rl, SZ_LEN)); u.spen.push_back(sub(u.pen, SZ_PEN)); u.stbi.push_back(sub(u.tbi, SZ_TBI));
            u.stbj.push_back(sub(u.tbj, SZ_TBI)); u.stb.push_back(sub(u.tb, SZ_TB));
        }
    }
    auto sync_in = [&]() { for (auto &u : cus) for (auto *bo : {&u.q, &u.r, &u.ql, &u.rl, &u.pen}) bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); };
    auto sync_out = [&]() { for (auto &u : cus) for (auto *bo : {&u.tbi, &u.tbj, &u.tb}) bo->sync(XCL_BO_SYNC_BO_FROM_DEVICE); };
    auto run_all = [&]() {
        // one issuing thread per CU, each keeping up to `inflight` runs outstanding on its CU (a single
        // round-robin thread blocked on one CU's oldest run and starved the others: head-of-line stalls)
        std::vector<std::thread> th;
        std::vector<clk::time_point> cu_done(nk);
        const auto t0 = clk::now();
        for (int c = 0; c < nk; c++)
            th.emplace_back([&, c]() {
                CU &u = cus[c];
                std::deque<xrt::run> q;
                for (size_t i = 0; i < u.batches.size(); i++) {
                    if ((int)q.size() >= inflight) { q.front().wait(); q.pop_front(); }
                    q.push_back(u.k(u.sq[i], u.sr[i], u.sql[i], u.srl[i], u.spen[i], u.stbi[i], u.stbj[i], u.stb[i]));
                }
                for (auto &r : q) r.wait();
                cu_done[c] = clk::now();
            });
        for (auto &t : th) t.join();
        if (std::getenv("HOST_CU_TIMES")) {
            std::fprintf(stderr, "cu_done_s");
            for (int c = 0; c < nk; c++) std::fprintf(stderr, " %.4f", secs(t0, cu_done[c]));
            std::fprintf(stderr, "\n");
        }
    };

    // ---- warm-up + correctness pass
    sync_in();
    run_all();
    sync_out();
    // collect raw kernel lines; flag Z-overflow sentinels
    std::vector<std::string> lines(npairs);
    std::vector<int> ovf;
    long anomalies = 0;
    for (int b = 0; b < nbatch; b++) {
        CU &u = cus[b % nk];
        const size_t i = b / nk;
        const idx_h *tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(SZ_TBI));
        const idx_h *tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(SZ_TBI));
        const uint8_t *tb = u.tb.map<uint8_t *>() + i * align4k(SZ_TB);
        for (int j = 0; j < NB && b * NB + j < npairs; j++) {
            std::string st; bool full = true;
            for (int k = 0; k < TBL; k++) {
                const int v = tb[(size_t)k * NB + j] & 7;
                st += char('0' + v);
                if (v == 0) { full = false; break; }
            }
            const int id = b * NB + j;
            lines[id] = std::to_string(tbi[j]) + ' ' + std::to_string(tbj[j]) + ' ' + (full ? "1 " : "0 ") + st;
            const bool si = tbi[j] < 0, sj = tbj[j] < 0;
            if (si != sj) anomalies++;
            if (si && sj) {
                if (st != "0") anomalies++;
                ovf.push_back(id);
            }
        }
    }
    if (!ovf_out.empty()) {
        std::ofstream fv(ovf_out);
        for (int id : ovf) fv << id << ' ' << lines[id] << '\n';
    }
    // CPU fallback (bit-exact affine_ref port) over a list of pair ids; returns wall seconds
    AffinePen fpen;
    fpen.match = match; fpen.mismatch = mismatch; fpen.open = open; fpen.extend = extend;
    fpen.ib = 16 - INT_FRAC_BITS;  // LONG_TILE: ap_fixed<16,16>
    fpen.ninf = fpen.ib >= 16 ? -30000 : -1024;
    std::vector<double> fb_ms(npairs, 0.0);
    auto fallback = [&](const std::vector<int> &ids, std::vector<std::string> &dst) {
        auto t0 = clk::now();
        std::atomic<size_t> nxt{0};
        std::vector<std::thread> th;
        const int T = std::min<int>(fb_threads, std::max<size_t>(1, ids.size()));
        for (int t = 0; t < T; t++)
            th.emplace_back([&]() {
                std::vector<uint8_t> P, qv, rv;
                for (size_t k; (k = nxt++) < ids.size();) {
                    auto a0 = clk::now();
                    const int id = ids[k];
                    const auto &qs = pairs[id].first, &rs = pairs[id].second;
                    qv.resize(qs.size()); rv.resize(rs.size());
                    for (size_t x = 0; x < qs.size(); x++) qv[x] = b2n(qs[x]);
                    for (size_t x = 0; x < rs.size(); x++) rv[x] = b2n(rs[x]);
                    dst[k] = affine_fallback_fields(qv.data(), qv.size(), rv.data(), rv.size(), fpen, TBL, P);
                    fb_ms[id] = secs(a0, clk::now()) * 1e3;
                }
            });
        for (auto &t : th) t.join();
        return secs(t0, clk::now());
    };
    std::vector<double> t_fb;
    {
        std::vector<std::string> rec(ovf.size());
        t_fb.push_back(fallback(ovf, rec));
        for (size_t k = 0; k < ovf.size(); k++) lines[ovf[k]] = rec[k];
    }
    double fb_cpu_sum = 0, fb_cpu_max = 0;
    for (int id : ovf) { fb_cpu_sum += fb_ms[id]; fb_cpu_max = std::max(fb_cpu_max, fb_ms[id]); }
    // optional in-situ identity check of the fallback against non-flagged hardware lines
    long fbv_n = 0, fbv_bad = 0;
    if (fb_verify > 0) {
        std::vector<int> ids;
        std::vector<char> isov(npairs, 0);
        for (int id : ovf) isov[id] = 1;
        for (int id = 0; id < npairs && (int)ids.size() < fb_verify; id++) if (!isov[id]) ids.push_back(id);
        std::vector<std::string> rec(ids.size());
        fallback(ids, rec);
        for (size_t k = 0; k < ids.size(); k++) {
            fbv_n++;
            if (rec[k] != lines[ids[k]]) {
                if (fbv_bad < 5) std::fprintf(stderr, "fb-verify MISMATCH id=%d\n  hw: %.120s\n  fb: %.120s\n", ids[k], lines[ids[k]].c_str(), rec[k].c_str());
                fbv_bad++;
            }
        }
    }
    {
        std::ofstream fo(out_path);
        for (int id = 0; id < npairs; id++) fo << id << " 0 " << lines[id] << '\n';
    }
    // ---- timed runs
    std::vector<double> t_kern, t_e2e;
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); run_all(); auto b = clk::now();
        t_kern.push_back(secs(a, b));
    }
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); sync_in(); run_all(); sync_out(); auto b = clk::now();
        t_e2e.push_back(secs(a, b));
    }
    for (int r = 0; r < reps && !ovf.empty(); r++) {  // fallback timing repeats (results discarded)
        std::vector<std::string> rec(ovf.size());
        t_fb.push_back(fallback(ovf, rec));
    }
    // ---- optional sustained phase for power measurement (kernel-only loop for `duration` seconds)
    double dur_s = 0, dur_start = 0, dur_end = 0;
    long dur_passes = 0;
    if (duration > 0) {
        auto wall = []() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };
        dur_start = wall();
        auto a = clk::now();
        while (secs(a, clk::now()) < duration) { run_all(); dur_passes++; }
        dur_s = secs(a, clk::now());
        dur_end = wall();
    }
    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
    const double tk = med(t_kern), te = med(t_e2e), tf = ovf.empty() ? 0.0 : med(t_fb);
    double cells = 0;
    for (auto &p : pairs) cells += (double)p.first.size() * p.second.size();
#ifdef KERN_AFFINE
    std::printf("{\"kernel\": \"global_affine\", \"penalties\": [%d, %d, %d, %d],\n", match, mismatch, open, extend);
#else
    std::printf("{\"kernel\": \"local_linear\", \"penalties\": [%d, %d, %d],\n", match, mismatch, gap);
#endif
    std::printf(" \"pairs\": %d, \"batches\": %d, \"nk\": %d, \"nb\": %d, \"inflight\": %d, \"reps\": %d,\n", npairs, nbatch, nk, NB, inflight, reps);
    std::printf(" \"kernel_s\": [");
    for (size_t i = 0; i < t_kern.size(); i++) std::printf("%s%.6f", i ? ", " : "", t_kern[i]);
    std::printf("], \"e2e_s\": [");
    for (size_t i = 0; i < t_e2e.size(); i++) std::printf("%s%.6f", i ? ", " : "", t_e2e[i]);
    std::printf("],\n \"kernel_median_s\": %.6f, \"e2e_median_s\": %.6f,\n", tk, te);
    if (duration > 0)
        std::printf(" \"sustain_s\": %.3f, \"sustain_passes\": %ld, \"sustain_aligns_per_s\": %.1f, \"sustain_start_epoch\": %.3f, \"sustain_end_epoch\": %.3f,\n",
                    dur_s, dur_passes, dur_passes * (double)npairs / dur_s, dur_start, dur_end);
    std::printf(" \"overflow_pairs\": %zu, \"overflow_rate\": %.6f, \"sentinel_anomalies\": %ld, \"fallback_threads\": %d, \"fallback_s\": %.6f,\n",
                ovf.size(), (double)ovf.size() / npairs, anomalies, fb_threads, tf);
    std::printf(" \"fallback_cpu_ms_mean\": %.3f, \"fallback_cpu_ms_max\": %.3f, \"fb_verify_pairs\": %ld, \"fb_verify_mismatches\": %ld,\n",
                ovf.empty() ? 0.0 : fb_cpu_sum / ovf.size(), fb_cpu_max, fbv_n, fbv_bad);
    std::printf(" \"aligns_per_s_kernel_incl_fallback\": %.1f, \"aligns_per_s_kernel_overlap_fallback\": %.1f,\n",
                npairs / (tk + tf), npairs / std::max(tk, tf));
    std::printf(" \"aligns_per_s_kernel\": %.1f, \"aligns_per_s_e2e\": %.1f, \"gcups_kernel\": %.4f, \"gcups_e2e\": %.4f}\n",
                npairs / tk, npairs / te, cells / tk / 1e9, cells / te / 1e9);
    return 0;
}
