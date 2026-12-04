// XRT host for the E7 traceback-to-HBM kernel (seq_align_tbhbm, NK=1).
// Block b of every invocation writes its packed pointer words to its own m_axi port (HBM channel chosen at
// link time). TB output BOs form a ring of `--ring` invocation slots per block:
//   correctness pass: all pairs, R invocations at a time, dumps synced back and traced back on the host;
//   timed pass (kernel-only): all invocations back to back through the ring, no readback.
// Build: g++ -DMAX_QUERY_LENGTH=L -DMAX_REFERENCE_LENGTH=L -DN_BLOCKS=NB -DPE_NUM=PE -DTB_SCHEME=1|2 -DTYPE_FRAC_BITS=4
#include <xrt/xrt_bo.h>
#include <xrt/xrt_device.h>
#include <xrt/xrt_kernel.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "tbhbm_decode.h"

static const int QL = MAX_QUERY_LENGTH, RL = MAX_REFERENCE_LENGTH, NB = N_BLOCKS;
static const int W = TB_SCHEME == 1 ? 2 * PE_NUM : 8 * ((PE_NUM + 4) / 5);
static const long TBMEM = (long)(QL / PE_NUM) * (RL + PE_NUM - 1);
static const size_t SZ_DUMP = (size_t)((TBMEM * W + 511) / 512 + 1) * 64;
// sub-buffer stride: 64 B (one 512-b AXI beat); keeps 100k-pair inputs inside one 256 MB HBM pseudo-channel.
static size_t a4k(size_t x) { return (x + 63) & ~size_t(63); }
static uint8_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }
using clk = std::chrono::high_resolution_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }
static const size_t SZ_Q = (size_t)QL * NB, SZ_R = (size_t)RL * NB, SZ_LEN = 2 * NB, SZ_PEN = 6 * NB;

int main(int argc, char **argv) {
    std::string xclbin, pairs_path, out_path, bdf = "0000:02:00.1";
    int inflight = 4, reps = 5, ring = 32, duration = 0, match = 2, mismatch = -3, gap = -1;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto nx = [&]() { return std::string(argv[++i]); };
        if (a == "--xclbin") xclbin = nx(); else if (a == "--pairs") pairs_path = nx(); else if (a == "--out") out_path = nx();
        else if (a == "--inflight") inflight = std::stoi(nx()); else if (a == "--reps") reps = std::stoi(nx());
        else if (a == "--ring") ring = std::stoi(nx()); else if (a == "--bdf") bdf = nx();
        else if (a == "--duration") duration = std::stoi(nx()); else if (a == "--nk") { if (std::stoi(nx()) != 1) { std::cerr << "E7 host: NK=1 only\n"; return 2; } }
        else if (a == "--match") match = std::stoi(nx()); else if (a == "--mismatch") mismatch = std::stoi(nx()); else if (a == "--gap") gap = std::stoi(nx());
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
    std::vector<std::pair<std::string, std::string>> pairs;
    { std::ifstream f(pairs_path); std::string q, r; while (f >> q >> r) pairs.emplace_back(q, r); }
    const int npairs = pairs.size(), nbatch = (npairs + NB - 1) / NB;
    ring = std::min(ring, nbatch);

    xrt::device dev(bdf);
    auto uuid = dev.load_xclbin(xclbin);
    xrt::kernel k(dev, uuid, "seq_align_tbhbm:{seq_align_tbhbm_1}");
    auto mk = [&](size_t bytes, int arg) { return xrt::bo(dev, std::max<size_t>(bytes, 4096), k.group_id(arg)); };
    xrt::bo q = mk(nbatch * a4k(SZ_Q), 0), r = mk(nbatch * a4k(SZ_R), 1), ql = mk(nbatch * a4k(SZ_LEN), 2),
            rl = mk(nbatch * a4k(SZ_LEN), 3), pen = mk(nbatch * a4k(SZ_PEN), 4), tbi = mk(nbatch * a4k(SZ_LEN), 5),
            tbj = mk(nbatch * a4k(SZ_LEN), 6);
    std::vector<xrt::bo> dump;  // one ring BO per block
    for (int b = 0; b < NB; b++) dump.push_back(mk(ring * a4k(SZ_DUMP), 7 + b));
    {
        auto *pq = q.map<uint8_t *>(), *pr = r.map<uint8_t *>();
        auto *pql = ql.map<uint8_t *>(), *prl = rl.map<uint8_t *>(), *ppen = pen.map<uint8_t *>();
        for (int bt = 0; bt < nbatch; bt++) {
            uint8_t *bq = pq + bt * a4k(SZ_Q), *br = pr + bt * a4k(SZ_R);
            int16_t *bql = (int16_t *)(pql + bt * a4k(SZ_LEN)), *brl = (int16_t *)(prl + bt * a4k(SZ_LEN)), *bp = (int16_t *)(ppen + bt * a4k(SZ_PEN));
            std::memset(bq, 0, SZ_Q); std::memset(br, 0, SZ_R);
            for (int j = 0; j < NB; j++) {
                const auto &p = pairs[std::min(bt * NB + j, npairs - 1)];
                for (size_t x = 0; x < p.first.size(); x++) bq[x * NB + j] = b2n(p.first[x]);
                for (size_t x = 0; x < p.second.size(); x++) br[x * NB + j] = b2n(p.second[x]);
                bql[j] = p.first.size(); brl[j] = p.second.size();
                bp[3 * j] = mismatch * (1 << TYPE_FRAC_BITS); bp[3 * j + 1] = match * (1 << TYPE_FRAC_BITS); bp[3 * j + 2] = gap * (1 << TYPE_FRAC_BITS);
            }
        }
    }
    auto sub = [](xrt::bo &p, size_t per, size_t i) { return xrt::bo(p, per, i * a4k(per)); };
    std::vector<xrt::bo> sq, sr, sql, srl, spen, stbi, stbj;
    for (int bt = 0; bt < nbatch; bt++) {
        sq.push_back(sub(q, SZ_Q, bt)); sr.push_back(sub(r, SZ_R, bt)); sql.push_back(sub(ql, SZ_LEN, bt));
        srl.push_back(sub(rl, SZ_LEN, bt)); spen.push_back(sub(pen, SZ_PEN, bt)); stbi.push_back(sub(tbi, SZ_LEN, bt)); stbj.push_back(sub(tbj, SZ_LEN, bt));
    }
    std::vector<std::vector<xrt::bo>> sd(NB);
    for (int b = 0; b < NB; b++) for (int s = 0; s < ring; s++) sd[b].push_back(sub(dump[b], SZ_DUMP, s));
    for (auto *bo : {&q, &r, &ql, &rl, &pen}) bo->sync(XCL_BO_SYNC_BO_TO_DEVICE);

    auto launch = [&](int bt) {
        xrt::run run(k);
        run.set_arg(0, sq[bt]); run.set_arg(1, sr[bt]); run.set_arg(2, sql[bt]); run.set_arg(3, srl[bt]);
        run.set_arg(4, spen[bt]); run.set_arg(5, stbi[bt]); run.set_arg(6, stbj[bt]);
        for (int b = 0; b < NB; b++) run.set_arg(7 + b, sd[b][bt % ring]);
        run.start();
        return run;
    };
    auto run_range = [&](int lo, int hi) {
        std::deque<xrt::run> dq;
        for (int bt = lo; bt < hi; bt++) {
            if ((int)dq.size() >= inflight) { dq.front().wait(); dq.pop_front(); }
            dq.push_back(launch(bt));
        }
        for (auto &x : dq) x.wait();
    };
    // ---- correctness pass
    std::ofstream fo(out_path);
    std::vector<uint8_t> buf(SZ_DUMP);
    for (int lo = 0; lo < nbatch; lo += ring) {
        const int hi = std::min(nbatch, lo + ring);
        run_range(lo, hi);
        tbi.sync(XCL_BO_SYNC_BO_FROM_DEVICE); tbj.sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        for (auto &d : dump) d.sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        for (int bt = lo; bt < hi; bt++) {
            const int16_t *ti = (const int16_t *)(tbi.map<uint8_t *>() + bt * a4k(SZ_LEN)), *tj = (const int16_t *)(tbj.map<uint8_t *>() + bt * a4k(SZ_LEN));
            for (int j = 0; j < NB && bt * NB + j < npairs; j++) {
                const auto &p = pairs[bt * NB + j];
                const uint8_t *src = dump[j].map<uint8_t *>() + (bt % ring) * a4k(SZ_DUMP);
                fo << (bt * NB + j) << " 0 " << ti[j] << ' ' << tj[j] << " 0 "
                   << tbhbm::traceback(src, p.first.size(), p.second.size(), PE_NUM, TB_SCHEME) << '\n';
            }
        }
    }
    fo.close();
    // ---- timed pass (kernel-only; TB words still written to HBM, just not read back)
    std::vector<double> tk;
    for (int i = 0; i < reps; i++) { auto a = clk::now(); run_range(0, nbatch); tk.push_back(secs(a, clk::now())); }
    double dur_s = 0, ds = 0, de = 0; long passes = 0;
    if (duration > 0) {
        auto wall = []() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };
        ds = wall(); auto a = clk::now();
        while (secs(a, clk::now()) < duration) { run_range(0, nbatch); passes++; }
        dur_s = secs(a, clk::now()); de = wall();
    }
    std::sort(tk.begin(), tk.end());
    const double t = tk[tk.size() / 2];
    double cells = 0, tbbytes = 0;
    for (auto &p : pairs) { cells += (double)p.first.size() * p.second.size(); tbbytes += tbhbm::dump_bytes(p.first.size(), p.second.size(), PE_NUM, TB_SCHEME); }
    std::printf("{\"pairs\": %d, \"batches\": %d, \"nk\": 1, \"nb\": %d, \"inflight\": %d, \"reps\": %d, \"ring\": %d, \"word_bits\": %d,\n", npairs, nbatch, NB, inflight, reps, ring, W);
    std::printf(" \"kernel_median_s\": %.6f, \"aligns_per_s_kernel\": %.1f, \"gcups_kernel\": %.4f, \"tb_bytes_per_pass\": %.0f, \"tb_write_gbps\": %.3f,\n",
                t, npairs / t, cells / t / 1e9, tbbytes, tbbytes / t / 1e9);
    if (duration > 0)
        std::printf(" \"sustain_s\": %.3f, \"sustain_passes\": %ld, \"sustain_aligns_per_s\": %.1f, \"sustain_start_epoch\": %.3f, \"sustain_end_epoch\": %.3f,\n", dur_s, passes, passes * (double)npairs / dur_s, ds, de);
    std::printf(" \"aligns_per_s_e2e\": null}\n");
    return 0;
}
