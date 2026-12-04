// host_gl_io_evloop.cpp (2026-11-30, notes/pcie_io/NOTES.md): copy of host_gl_fast_evloop.cpp (FAST_IO + FAST_KB,
// NW-short) for measuring and raising END-TO-END throughput. Kernel-only passes, the warm-up output file and the serial
// e2e passes keep host_gl_fast_evloop.cpp's definitions (aligns_per_s_kernel / aligns_per_s_e2e have the same meaning).
//
// Formats (compile time, must match the xclbin):
//   -DPK_IN=0  1 byte per base (dphls_short4_clk)      -DPK_IN=1  2-bit bases (dphls_short4_io SHORT_PK_IN)
//   -DPK_OUT=0 1 byte per path code (dphls_short4_clk) -DPK_OUT=1 2-bit path words (dphls_short4_io SHORT_PK_OUT)
//   The packed layouts come from dphls_short4_io/include/pk_fmt.h (the same code the csim / cosim testbench uses).
//
// What is timed (all wall clock on the host thread, medians over --reps passes of all pairs):
//   kernel   : barriered pass of kernel runs only (inputs already on the card, outputs left there).
//   e2e      : SERIAL, as host_gl_fast_evloop: sync every input BO whole -> kernel pass -> sync every output BO whole.
//              Host buffers are pre-packed (format conversion outside the timer). Breakdown: e2e_in_s / e2e_run_s /
//              e2e_out_s, and bytes moved per pair.
//   pipe     : OVERLAPPED, pre-packed: per call (one kernel run of kb batches) its input ranges are synced by H2D worker
//              threads, the event loop starts the call as soon as its inputs are on the card (and a run slot of its CU
//              is free), and D2H worker threads sync its output ranges as soon as it completes. H2D, kernels and D2H of
//              different calls overlap (PCIe is full duplex). Timer = first H2D start .. last D2H end. The penalties
//              sync is trimmed to the first 64 B of each call (the kernel reads penalties[0] only).
//   conv     : as pipe, but the host format conversion is INSIDE the timer: the H2D workers pack the call from the
//              ASCII pairs in memory (std::string) into the BO, the D2H workers unpack the call's outputs into a
//              per-pair 1-byte-per-code path array (codes up to the terminating 0) plus int16 end coordinates. Run for
//              each worker count in --conv-threads (H2D and D2H each get that many threads).
//   Validation of pipe / conv: before every pass (outside the timer) all host buffers, inputs and outputs, are
//   overwritten with garbage and synced to the card whole, then (pipe only) the host inputs are re-packed; so a call
//   started before its H2D landed, or a missing D2H, shows as a mismatch. Every pass is compared (parsed records: end
//   coordinates + path to its terminator) with the warm-up pass, which the card scripts check against the oracle.
//   host_unpack_s: one single-thread unpack of all outputs into the 1-byte path array (informational).
//   bw probe (--bw-probe): whole-BO H2D, D2H and concurrent H2D+D2H sync rates without kernels.
//
// Build: scripts/build_host_gl_io.sh <NB> <LEN> <PK_IN> <PK_OUT>
// Usage: as host_gl_fast_evloop.cpp plus [--pipe-reps N] [--io-threads T] [--conv-threads 1,2,4] [--io-pin LIST]
//        [--bw-probe] [--no-pipe]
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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <random>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "pk_fmt.h"
#include <immintrin.h>  // _pext_u64 (BMI2; node08 Xeon E5-2640 v4 has it)

#ifndef MAX_QUERY_LENGTH
#error "define MAX_QUERY_LENGTH/MAX_REFERENCE_LENGTH/N_BLOCKS"
#endif
#if !defined(FAST_IO) || !defined(FAST_KB)
#error "host_gl_io_evloop needs -DFAST_IO -DFAST_KB"
#endif
#ifndef PK_IN
#define PK_IN 0
#endif
#ifndef PK_OUT
#define PK_OUT 0
#endif
static const int QL = MAX_QUERY_LENGTH, RL = MAX_REFERENCE_LENGTH, NB = N_BLOCKS, TBL = QL + RL;
static const int INT_FRAC_BITS = TYPE_FRAC_BITS;

static size_t align4k(size_t x) { return (x + 63) & ~size_t(63); }
using clk = std::chrono::high_resolution_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }

typedef int16_t idx_h;
// bytes per hardware batch of NB pairs
static const size_t SZ_Q = PK_IN ? pkf::in_batch_bytes(NB, QL) : (size_t)QL * NB;
static const size_t SZ_R = PK_IN ? pkf::in_batch_bytes(NB, RL) : (size_t)RL * NB;
static const size_t SZ_LEN = sizeof(idx_h) * NB, SZ_PEN = 6 * NB, SZ_TBI = sizeof(idx_h) * NB;
static const size_t SZ_TB = PK_OUT ? pkf::out_batch_bytes(NB, TBL) : (size_t)TBL * NB;

struct CU {
    xrt::kernel k;
    xrt::bo q, r, ql, rl, pen, tbi, tbj, tb;
    std::vector<int> batches;
    std::vector<xrt::bo> sq, sr, sql, srl, spen, stbi, stbj, stb, spen64;
    std::vector<xrt::run> slots;
};

static std::vector<int> parse_list(const std::string &s) {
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
// Pin a thread from its parent right after creation. A new thread inherits the parent's affinity: the event-loop
// thread is pinned to one CPU and busy-polls, so a worker it spawned waited ~8 ms (a scheduler slice) on that CPU
// before it could run and pin itself (measured, notes/pcie_io/NOTES.md).
static void pin_thread(std::thread &t, int cpu) {
    if (cpu < 0) return;
    cpu_set_t cs;
    CPU_ZERO(&cs);
    CPU_SET(cpu, &cs);
    pthread_setaffinity_np(t.native_handle(), sizeof(cs), &cs);
}
static void pin_self(int cpu) {
    cpu_set_t cs;
    CPU_ZERO(&cs);
    CPU_SET(cpu, &cs);
    if (pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs) != 0) std::fprintf(stderr, "WARNING: pin to cpu %d failed\n", cpu);
}

int main(int argc, char **argv) {
    std::string xclbin, pairs_path, out_path, bdf = "0000:02:00.1", mode = "evloop", pin, io_pin = "4-23", conv_list = "1,2,4,8";
    int nk = 1, kb = 1, kb_balance = 0, inflight = 4, reps = 5, pipe_reps = -1, io_threads = 2, bw_probe = 0, no_pipe = 0;
    int match = 2, mismatch = -3, gap = -1, range_sync = 0, no_scribble = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto nx = [&]() { if (i + 1 >= argc) { std::cerr << "missing value for " << a << "\n"; std::exit(2); } return std::string(argv[++i]); };
        if (a == "--xclbin") xclbin = nx();
        else if (a == "--pairs") pairs_path = nx();
        else if (a == "--out") out_path = nx();
        else if (a == "--nk") nk = std::stoi(nx());
        else if (a == "--kb") kb = std::stoi(nx());
        else if (a == "--kb-balance") kb_balance = 1;
        else if (a == "--inflight") inflight = std::stoi(nx());
        else if (a == "--reps") reps = std::stoi(nx());
        else if (a == "--pipe-reps") pipe_reps = std::stoi(nx());
        else if (a == "--io-threads") io_threads = std::stoi(nx());
        else if (a == "--conv-threads") conv_list = nx();
        else if (a == "--io-pin") io_pin = nx();
        else if (a == "--bw-probe") bw_probe = 1;
        else if (a == "--no-pipe") no_pipe = 1;
        else if (a == "--range-sync") range_sync = 1;
        else if (a == "--trace") setenv("HOST_PIPE_TRACE", "1", 1);  // per-call timeline of one overlapped pass (stderr)
        else if (a == "--no-scribble") no_scribble = 1;  // diagnostic only: overlapped passes without the garbage fill
        else if (a == "--bdf") bdf = nx();
        else if (a == "--mode") mode = nx();
        else if (a == "--pin") pin = nx();
        else if (a == "--match") match = std::stoi(nx());
        else if (a == "--mismatch") mismatch = std::stoi(nx());
        else if (a == "--gap") gap = std::stoi(nx());
        else { std::cerr << "unknown arg " << a << "\n"; return 2; }
    }
    if (mode != "evloop") { std::cerr << "host_gl_io_evloop: --mode evloop only\n"; return 2; }
    const std::vector<int> cpus = parse_list(pin), iocpus = parse_list(io_pin), convs = parse_list(conv_list);
    if (inflight < 1) inflight = 1;
    if (kb < 1) kb = 1;
    if (reps < 1) reps = 1;
    if (pipe_reps < 0) pipe_reps = reps;
    if (io_threads < 1) io_threads = 1;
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
    const int npairs = pairs.size(), nhb = (npairs + NB - 1) / NB, kb_req = kb;
    if (kb_balance && nk > 1) { const int c0 = (nhb + kb - 1) / kb, c1 = (c0 + nk - 1) / nk * nk; kb = (nhb + c1 - 1) / c1; }
    const int nbatch = (nhb + kb - 1) / kb;
    const size_t CQ = SZ_Q * kb, CR = SZ_R * kb, CLEN = SZ_LEN * kb, CPEN = SZ_PEN * kb, CTBI = SZ_TBI * kb, CTB = SZ_TB * kb;
    const size_t CPEN_TRIM = std::min<size_t>(64, CPEN);
    // dphls_short4_clk / _io SHORT_AXIW_WIDE writes tb_is / tb_js in whole chunks of LKA batches (up to one chunk past
    // kb * NB entries): give each call's slot whole chunks so the last call of a CU never writes past its buffer.
    const int LKA = ((8 * NB) % 32 == 0) ? 8 : (32 / NB);
    const size_t CTBI_SLOT = (size_t)((kb + LKA - 1) / LKA) * LKA * SZ_TBI;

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
    [[maybe_unused]] const uint8_t *lut = pkf::lut().v;

    // Fast ASCII -> 2-bit code (A0 C1 G2 T3) for 8 chars at once: code = ((c >> 1) & 3) ^ ((c >> 2) & 1) per byte
    // (exact for A/C/G/T only; fast_ok is false if any pair has another character, then the pk_fmt.h LUT path is used).
    bool fast_ok = true;
    for (auto &pr : pairs) for (const std::string *sp : {&pr.first, &pr.second}) for (char ch : *sp) if (ch != 'A' && ch != 'C' && ch != 'G' && ch != 'T') fast_ok = false;
    auto codes8 = [](const char *c) { uint64_t v; std::memcpy(&v, c, 8); return ((v >> 1) & 0x0303030303030303ULL) ^ ((v >> 2) & 0x0101010101010101ULL); };
    // one sequence into its slot: PK_IN: L / 4 bytes (pk_fmt.h layout); else L bytes, one code per byte
    auto put_seq = [&](uint8_t *d, int L, const std::string &sq) {
        const int n = sq.size();
        const char *c = sq.data();
        char tail[8];
        int x = 0;
#if PK_IN
        if (!fast_ok) { pkf::pack_seq(d, 0, L, c, n); return; }
        for (; x + 8 <= n; x += 8) { const uint16_t v = (uint16_t)_pext_u64(codes8(c + x), 0x0303030303030303ULL); std::memcpy(d + x / 4, &v, 2); }
        if (x < n) { std::memset(tail, 'A', 8); std::memcpy(tail, c + x, n - x); const uint16_t v = (uint16_t)_pext_u64(codes8(tail), 0x0303030303030303ULL); std::memcpy(d + x / 4, &v, 2); x += 8; }
        if (x < L) std::memset(d + x / 4, 0, (L - x) / 4);
#else
        if (!fast_ok) { for (; x < n; x++) d[x] = lut[(uint8_t)c[x]]; std::memset(d + n, 0, L - n); return; }
        for (; x + 8 <= n; x += 8) { const uint64_t v = codes8(c + x); std::memcpy(d + x, &v, 8); }
        if (x < n) { std::memset(tail, 'A', 8); std::memcpy(tail, c + x, n - x); const uint64_t v = codes8(tail); std::memcpy(d + x, &v, 8); x += 8; }
        if (x < L) std::memset(d + x, 0, L - x);
#endif
    };
    // Pack batches [h0, h1) of call b from the ASCII pairs into its CU's BO maps (inputs only).
    auto fill_part = [&](int b, int h0, int h1) {
        CU &u = cus[b % nk];
        const size_t i = b / nk;
        uint8_t *pq = u.q.map<uint8_t *>() + i * align4k(CQ), *pr = u.r.map<uint8_t *>() + i * align4k(CR);
        idx_h *pql = (idx_h *)(u.ql.map<uint8_t *>() + i * align4k(CLEN)), *prl = (idx_h *)(u.rl.map<uint8_t *>() + i * align4k(CLEN));
        int16_t *ppen = (int16_t *)(u.pen.map<uint8_t *>() + i * align4k(CPEN));
        for (int h = h0; h < h1; h++) {
            const int hb = b * kb + h;
            uint8_t *bq = pq + h * SZ_Q, *br = pr + h * SZ_R;
#if PK_IN
            if (SZ_Q > (size_t)NB * QL / 4) std::memset(bq + (size_t)NB * QL / 4, 0, SZ_Q - (size_t)NB * QL / 4);
            if (SZ_R > (size_t)NB * RL / 4) std::memset(br + (size_t)NB * RL / 4, 0, SZ_R - (size_t)NB * RL / 4);
            const int SQ = QL / 4, SR = RL / 4;
#else
            const int SQ = QL, SR = RL;
#endif
            for (int j = 0; j < NB; j++) {
                const int p = std::min(hb * NB + j, npairs - 1);  // pad the last batch/call with a valid pair
                const auto &qs = pairs[p].first, &rs = pairs[p].second;
                put_seq(bq + (size_t)j * SQ, QL, qs);
                put_seq(br + (size_t)j * SR, RL, rs);
                pql[h * NB + j] = qs.size(); prl[h * NB + j] = rs.size();
                int16_t *bp = ppen + (size_t)(h * NB + j) * 3;
                bp[0] = enc_pen(mismatch); bp[1] = enc_pen(match); bp[2] = enc_pen(gap);
            }
        }
    };
    auto fill_call = [&](int b) { fill_part(b, 0, kb); };
    // Output accessors (call b, batch h of the call, pair j of the batch)
    auto out_ptrs = [&](int b, int h, const idx_h *&tbi, const idx_h *&tbj, const uint8_t *&tb) {
        CU &u = cus[b % nk];
        const size_t i = b / nk;
        tbi = (const idx_h *)(u.tbi.map<uint8_t *>() + i * align4k(CTBI_SLOT) + h * SZ_TBI);
        tbj = (const idx_h *)(u.tbj.map<uint8_t *>() + i * align4k(CTBI_SLOT) + h * SZ_TBI);
        tb = u.tb.map<uint8_t *>() + i * align4k(CTB) + h * SZ_TB;
    };
    // Unpack one pair's path as 1 byte per code up to and including the terminating 0; returns bytes written.
    // PK_OUT: 256-entry tables (4 codes per byte -> 4 bytes; position of the first 0 code).
    [[maybe_unused]] static uint32_t u4[256];
    [[maybe_unused]] static uint8_t z4[256];
    for (int v = 0; v < 256; v++) {
        uint32_t w = 0; int z = 4;
        for (int k = 0; k < 4; k++) { const int c = (v >> (2 * k)) & 3; w |= (uint32_t)c << (8 * k); if (c == 0 && z == 4) z = k; }
        u4[v] = w; z4[v] = z;
    }
    auto unpack_pair = [&](const uint8_t *tb, int j, uint8_t *dst) -> int {
#if PK_OUT
        int k = 0;
        for (int w = 0; w < TBL / 32; w++) {
            const uint8_t *src = tb + 8 * ((size_t)w * NB + j);
            for (int y = 0; y < 8; y++, k += 4) {
                const uint8_t v = src[y];
                std::memcpy(dst + k, &u4[v], 4);
                if (z4[v] < 4) return k + z4[v] + 1;
            }
        }
        return k;
#else
        for (int k = 0; k < TBL; k++) { const uint8_t v = tb[(size_t)k * NB + j] & 7; dst[k] = v; if (v == 0) return k + 1; }
        return TBL;
#endif
    };
    // conv-mode output buffers (per pair: TBL bytes of codes, int16 ends). The bytes after a path's terminator are
    // don't-care (the unpack may write up to 3 codes past it).
    std::vector<uint8_t> o_codes((size_t)npairs * TBL + 8);
    std::vector<idx_h> o_ti(npairs), o_tj(npairs);
    auto unpack_part = [&](int b, int h0, int h1) {
        for (int h = h0; h < h1; h++) {
            const int hb = b * kb + h;
            const idx_h *tbi, *tbj; const uint8_t *tb;
            out_ptrs(b, h, tbi, tbj, tb);
            for (int j = 0; j < NB && hb * NB + j < npairs; j++) {
                const int p = hb * NB + j;
                o_ti[p] = tbi[j]; o_tj[p] = tbj[j];
                unpack_pair(tb, j, &o_codes[(size_t)p * TBL]);
            }
        }
    };
    auto unpack_call = [&](int b) { unpack_part(b, 0, kb); };
    // run f(b, h0, h1) on T threads over the call's batches (pinned to cpus)
    auto par_call = [&](int T, const std::vector<int> &pcpu, int b, const std::function<void(int, int, int)> &f) {
        if (T <= 1) { f(b, 0, kb); return; }
        std::vector<std::thread> th;
        for (int t = 0; t < T; t++)
        {
            th.emplace_back([&, t]() { if (!pcpu.empty()) pin_self(pcpu[t % pcpu.size()]); f(b, (int)((long)kb * t / T), (int)((long)kb * (t + 1) / T)); });
            if (!pcpu.empty()) pin_thread(th.back(), pcpu[t % pcpu.size()]);
        }
        for (auto &x : th) x.join();
    };
    for (int c = 0; c < nk; c++) {
        CU &u = cus[c];
        const size_t nb = u.batches.size();
        auto mk = [&](size_t per, int arg) { return xrt::bo(dev, std::max<size_t>(1, nb) * align4k(per), u.k.group_id(arg)); };
        u.q = mk(CQ, 0); u.r = mk(CR, 1); u.ql = mk(CLEN, 2); u.rl = mk(CLEN, 3); u.pen = mk(CPEN, 4);
        u.tbi = mk(CTBI_SLOT, 5); u.tbj = mk(CTBI_SLOT, 6); u.tb = mk(CTB, 7);
        for (size_t i = 0; i < nb; i++) {
            auto sub = [&](xrt::bo &p, size_t per) { return xrt::bo(p, per, i * align4k(per)); };
            u.sq.push_back(sub(u.q, CQ)); u.sr.push_back(sub(u.r, CR)); u.sql.push_back(sub(u.ql, CLEN));
            u.srl.push_back(sub(u.rl, CLEN)); u.spen.push_back(sub(u.pen, CPEN)); u.stbi.push_back(sub(u.tbi, CTBI_SLOT));
            u.stbj.push_back(sub(u.tbj, CTBI_SLOT)); u.spen64.push_back(xrt::bo(u.pen, CPEN_TRIM, i * align4k(CPEN))); u.stb.push_back(sub(u.tb, CTB));
        }
        const int ns = (int)std::max<size_t>(1, std::min<size_t>(inflight, std::max<size_t>(1, nb)));
        for (int s = 0; s < ns; s++) u.slots.emplace_back(u.k);
    }
    auto fill_all = [&]() { for (int b = 0; b < nbatch; b++) fill_call(b); };
#if PK_IN
    // the fast packer must equal pk_fmt.h's pack_seq (the testbench's packer) byte for byte
    for (int p = 0; p < std::min(npairs, 4000); p++) {
        std::vector<uint8_t> x(QL / 4, 0xCC), y(QL / 4, 0x33);
        put_seq(x.data(), QL, pairs[p].first); pkf::pack_seq(y.data(), 0, QL, pairs[p].first.data(), (int)pairs[p].first.size());
        if (x != y) { std::fprintf(stderr, "FATAL: fast pack differs from pk_fmt.h at pair %d\n", p); return 6; }
    }
#endif
    fill_all();
    auto in_bos = [](CU &u) { return std::vector<xrt::bo *>{&u.q, &u.r, &u.ql, &u.rl, &u.pen}; };
    auto out_bos = [](CU &u) { return std::vector<xrt::bo *>{&u.tbi, &u.tbj, &u.tb}; };
    size_t bytes_in_whole = 0, bytes_out_whole = 0;
    for (auto &u : cus) { for (auto *bo : in_bos(u)) bytes_in_whole += bo->size(); for (auto *bo : out_bos(u)) bytes_out_whole += bo->size(); }
    auto sync_in = [&]() { for (auto &u : cus) for (auto *bo : in_bos(u)) bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); };
    auto sync_out = [&]() { for (auto &u : cus) for (auto *bo : out_bos(u)) bo->sync(XCL_BO_SYNC_BO_FROM_DEVICE); };
    // ranged per-call syncs (pipe / conv)
    // per-call syncs (pipe / conv): whole sub-buffer BOs by default; --range-sync uses bo.sync(dir, size, offset) on
    // the parent BO instead (same pass time once the workers are pinned from the parent, notes/pcie_io/NOTES.md)
    auto sync_in_call = [&](int b) {
        CU &u = cus[b % nk];
        const size_t i = b / nk;
        if (range_sync) {
            u.q.sync(XCL_BO_SYNC_BO_TO_DEVICE, CQ, i * align4k(CQ));
            u.r.sync(XCL_BO_SYNC_BO_TO_DEVICE, CR, i * align4k(CR));
            u.ql.sync(XCL_BO_SYNC_BO_TO_DEVICE, CLEN, i * align4k(CLEN));
            u.rl.sync(XCL_BO_SYNC_BO_TO_DEVICE, CLEN, i * align4k(CLEN));
            u.pen.sync(XCL_BO_SYNC_BO_TO_DEVICE, CPEN_TRIM, i * align4k(CPEN));
            return;
        }
        u.sq[i].sync(XCL_BO_SYNC_BO_TO_DEVICE); u.sr[i].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        u.sql[i].sync(XCL_BO_SYNC_BO_TO_DEVICE); u.srl[i].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        u.spen64[i].sync(XCL_BO_SYNC_BO_TO_DEVICE);
    };
    auto sync_out_call = [&](int b) {
        CU &u = cus[b % nk];
        const size_t i = b / nk;
        if (range_sync) {
            u.tbi.sync(XCL_BO_SYNC_BO_FROM_DEVICE, CTBI, i * align4k(CTBI_SLOT));
            u.tbj.sync(XCL_BO_SYNC_BO_FROM_DEVICE, CTBI, i * align4k(CTBI_SLOT));
            u.tb.sync(XCL_BO_SYNC_BO_FROM_DEVICE, CTB, i * align4k(CTB));
            return;
        }
        u.stbi[i].sync(XCL_BO_SYNC_BO_FROM_DEVICE); u.stbj[i].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        u.stb[i].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
    };
    const double bytes_in_call_pp = (double)nbatch * (CQ + CR + 2 * CLEN + CPEN_TRIM) / npairs;
    const double bytes_out_call_pp = (double)nbatch * (2 * CTBI_SLOT + CTB) / npairs;

    auto start_slot = [kb](CU &u, int s, size_t i) {
        xrt::run &r = u.slots[s];
        r.set_arg(0, u.sq[i]); r.set_arg(1, u.sr[i]); r.set_arg(2, u.sql[i]); r.set_arg(3, u.srl[i]);
        r.set_arg(4, u.spen[i]); r.set_arg(5, u.stbi[i]); r.set_arg(6, u.stbj[i]); r.set_arg(7, u.stb[i]);
        r.set_arg(8, kb);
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
    // Event-loop pass. ready (optional): call b may start only once ready[b] != 0. on_done (optional): called with b
    // when call b completes.
    std::vector<std::atomic<int>> ready(nbatch);
    // HOST_PIPE_TRACE=1: per-call timeline of one overlapped pass (stderr): H2D begin/end, kernel start/done, D2H begin/end
    const bool trace = std::getenv("HOST_PIPE_TRACE") != nullptr;
    std::mutex trmu; std::vector<std::tuple<double, char, int>> tr; clk::time_point tr0;
    auto ev = [&](char e, int b) { if (!trace) return; const double t = secs(tr0, clk::now()); std::lock_guard<std::mutex> l(trmu); tr.emplace_back(t, e, b); };
    auto run_pass = [&](bool gated, const std::function<void(int)> *on_done) {
        std::vector<std::deque<int>> q(nk);
        std::vector<std::deque<size_t>> qi(nk);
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
                        if (on_done) { ev('K', u.batches[qi[c].front()]); (*on_done)(u.batches[qi[c].front()]); }
                        freel[c].push_back(q[c].front()); q[c].pop_front(); qi[c].pop_front(); prog = true;
                    } else if (fatal_state(st)) die("run failed", c, st);
                    else break;
                }
                while (!freel[c].empty() && nxt[c] < nb && (!gated || ready[u.batches[nxt[c]]].load(std::memory_order_acquire))) {
                    const int s = freel[c].back(); freel[c].pop_back();
                    qi[c].push_back(nxt[c]);
                    if (gated) ev('k', u.batches[nxt[c]]);
                    start_slot(u, s, nxt[c]++); q[c].push_back(s); prog = true;
                }
                if (q[c].empty() && nxt[c] >= nb) { fin[c] = 1; live--; }
            }
            if (prog) last_progress = clk::now();
            else if (secs(last_progress, clk::now()) > 20.0) die("no completion for 20 s", -1, -1);
        }
    };
    // Overlapped pass. pre-packed (conv = false): T H2D sync workers (call b on worker b % T, in call order), the event
    // loop on this thread, T D2H sync workers fed by completions. conv = true: one H2D worker per stage, packing call b
    // with T threads, then a sync thread; D2H: a sync thread, then an unpack stage with T threads. Packing of call b+1
    // overlaps the H2D of call b; the unpack of call b overlaps the D2H of call b+1.
    struct BQ {  // tiny blocking queue of call ids (-1 = end)
        std::mutex m; std::condition_variable c; std::deque<int> d;
        void push(int v) { { std::lock_guard<std::mutex> l(m); d.push_back(v); } c.notify_one(); }
        int pop() { std::unique_lock<std::mutex> l(m); c.wait(l, [&] { return !d.empty(); }); int v = d.front(); d.pop_front(); return v; }
    };
    auto pipe_pass = [&](int T, bool conv) -> double {
        for (int b = 0; b < nbatch; b++) ready[b].store(0);
        BQ doneq, packedq, syncedq;
        const auto t0 = clk::now();
        tr0 = t0; tr.clear();
        std::vector<std::thread> th;
        // cpu plan: iocpus[0..] = H2D sync / D2H sync / stage coordinators; conv packers / unpackers after them
        auto cpu = [&](int k) { return iocpus.empty() ? -1 : iocpus[k % iocpus.size()]; };
        std::vector<int> pk_cpu, up_cpu;
        for (int t = 0; t < T; t++) { pk_cpu.push_back(cpu(4 + t)); up_cpu.push_back(cpu(4 + T + t)); }
        if (!conv) {
            for (int k = 0; k < T; k++)
                th.emplace_back([&, k]() {
                    ev('s', k); if (cpu(k) >= 0) pin_self(cpu(k)); ev('p', k);
                    for (int b = k; b < nbatch; b += T) { ev('h', b); sync_in_call(b); ev('H', b); ready[b].store(1, std::memory_order_release); }
                });
            for (int k = 0; k < T; k++)
                th.emplace_back([&, k]() {
                    ev('s', T + k); if (cpu(T + k) >= 0) pin_self(cpu(T + k)); ev('p', T + k);
                    for (int b; (b = doneq.pop()) >= 0;) { ev('d', b); sync_out_call(b); ev('D', b); }
                });
        } else {
            th.emplace_back([&]() {  // pack stage
                if (cpu(0) >= 0) pin_self(cpu(0));
                for (int b = 0; b < nbatch; b++) { par_call(T, pk_cpu, b, fill_part); packedq.push(b); }
                packedq.push(-1);
            });
            th.emplace_back([&]() {  // H2D sync
                if (cpu(1) >= 0) pin_self(cpu(1));
                for (int b; (b = packedq.pop()) >= 0;) { sync_in_call(b); ready[b].store(1, std::memory_order_release); }
            });
            th.emplace_back([&]() {  // D2H sync
                if (cpu(2) >= 0) pin_self(cpu(2));
                for (int b; (b = doneq.pop()) >= 0;) { sync_out_call(b); syncedq.push(b); }
                syncedq.push(-1);
            });
            th.emplace_back([&]() {  // unpack stage
                if (cpu(3) >= 0) pin_self(cpu(3));
                for (int b; (b = syncedq.pop()) >= 0;) par_call(T, up_cpu, b, unpack_part);
            });
        }
        std::function<void(int)> od = [&](int b) { doneq.push(b); };
        {  // pin every worker from here (creation order = the cpu plan below)
            std::vector<int> plan;
            if (!conv) { for (int k = 0; k < T; k++) plan.push_back(cpu(k)); for (int k = 0; k < T; k++) plan.push_back(cpu(T + k)); }
            else plan = {cpu(0), cpu(1), cpu(2), cpu(3)};
            for (size_t x = 0; x < th.size() && x < plan.size(); x++) pin_thread(th[x], plan[x]);
        }
        ev('r', 0); run_pass(true, &od);
        for (int k = 0; k < (conv ? 1 : T); k++) doneq.push(-1);
        for (auto &t : th) t.join();
        return secs(t0, clk::now());
    };
    if (!cpus.empty()) pin_self(cpus[0]);

    // ---- optional bandwidth probe (no kernels): whole-BO syncs
    double bw_h2d = 0, bw_d2h = 0, bw_dup_s = 0;
    if (bw_probe) {
        std::vector<double> a, b2, d;
        for (int r = 0; r < 3; r++) {
            auto t0 = clk::now(); sync_in(); auto t1 = clk::now(); sync_out(); auto t2 = clk::now();
            std::thread ti([&]() { if (!iocpus.empty()) pin_self(iocpus[0]); sync_in(); });
            std::thread to([&]() { if (!iocpus.empty()) pin_self(iocpus[1 % iocpus.size()]); sync_out(); });
            ti.join(); to.join(); auto t3 = clk::now();
            a.push_back(secs(t0, t1)); b2.push_back(secs(t1, t2)); d.push_back(secs(t2, t3));
        }
        std::sort(a.begin(), a.end()); std::sort(b2.begin(), b2.end()); std::sort(d.begin(), d.end());
        bw_h2d = bytes_in_whole / a[1] / 1e9; bw_d2h = bytes_out_whole / b2[1] / 1e9; bw_dup_s = d[1];
    }

    // ---- warm-up + correctness pass
    sync_in();
    run_pass(false, nullptr);
    sync_out();
    auto parsed_bo = [&]() {
        std::vector<std::string> out;
        std::vector<uint8_t> tmp(TBL);
        for (int b = 0; b < nbatch; b++)
            for (int h = 0; h < kb; h++) {
                const int hb = b * kb + h;
                const idx_h *tbi, *tbj; const uint8_t *tb;
                out_ptrs(b, h, tbi, tbj, tb);
                for (int j = 0; j < NB && hb * NB + j < npairs; j++) {
                    std::string r = std::to_string(tbi[j]) + ' ' + std::to_string(tbj[j]) + ' ';
                    const int n = unpack_pair(tb, j, tmp.data());
                    for (int k = 0; k < n; k++) r += char('0' + tmp[k]);
                    out.push_back(r);
                }
            }
        return out;
    };
    auto parsed_conv = [&]() {
        std::vector<std::string> out;
        for (int p = 0; p < npairs; p++) {
            std::string r = std::to_string(o_ti[p]) + ' ' + std::to_string(o_tj[p]) + ' ';
            const uint8_t *c = &o_codes[(size_t)p * TBL];
            for (int k = 0; k < TBL; k++) { r += char('0' + c[k]); if (c[k] == 0) break; }
            out.push_back(r);
        }
        return out;
    };
    const std::vector<std::string> parsed_ref = parsed_bo();
    {
        std::ofstream fo(out_path);
        for (int p = 0; p < npairs; p++) {
            const std::string &r = parsed_ref[p];  // "ti tj codes"
            const size_t s1 = r.find(' '), s2 = r.find(' ', s1 + 1);
            fo << p << " 0 " << r.substr(0, s1) << ' ' << r.substr(s1 + 1, s2 - s1 - 1) << " 0 " << r.substr(s2 + 1) << '\n';
        }
    }
    int verify_passes = 0, verify_bad = 0;
    auto check = [&](const std::vector<std::string> &cur, const char *what) {
        verify_passes++;
        int nd = 0, first = -1;
        for (size_t x = 0; x < cur.size(); x++) if (cur[x] != parsed_ref[x]) { nd++; if (first < 0) first = (int)x; }
        if (nd) {
            verify_bad++;
            std::fprintf(stderr, "VERIFY_DIAG %s pass %d: parsed records differing %d / %zu (first pair %d)\n  ref: %.120s\n  cur: %.120s\n",
                         what, verify_passes, nd, cur.size(), first, parsed_ref[first].c_str(), cur[first].c_str());
        }
    };
    // single-thread unpack of everything into the 1-byte path array (informational)
    double host_unpack_s;
    { auto a = clk::now(); for (int b = 0; b < nbatch; b++) unpack_call(b); host_unpack_s = secs(a, clk::now()); }
    check(parsed_conv(), "unpack");
    double host_pack_s;
    { auto a = clk::now(); fill_all(); host_pack_s = secs(a, clk::now()); }

    // ---- kernel-only timed passes
    std::vector<double> t_kern;
    for (int r = 0; r < reps; r++) { auto a = clk::now(); run_pass(false, nullptr); t_kern.push_back(secs(a, clk::now())); }
    // ---- serial e2e (host_gl_fast_evloop definition), with breakdown
    std::vector<double> t_e2e, t_in, t_run, t_out;
    for (int r = 0; r < reps; r++) {
        auto a = clk::now(); sync_in(); auto b1 = clk::now(); run_pass(false, nullptr); auto b2 = clk::now(); sync_out(); auto b = clk::now();
        t_e2e.push_back(secs(a, b)); t_in.push_back(secs(a, b1)); t_run.push_back(secs(b1, b2)); t_out.push_back(secs(b2, b));
        check(parsed_bo(), "serial");
    }
    // ---- overlapped passes, with garbage before every pass
    std::mt19937 rng(1);
    auto scribble = [&](bool refill) {
        const uint8_t g = (uint8_t)(0x40 + (rng() & 0x3f));
        for (auto &u : cus) {
            for (auto *bo : in_bos(u)) { std::memset(bo->map<uint8_t *>(), g, bo->size()); bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); }
            for (auto *bo : out_bos(u)) { std::memset(bo->map<uint8_t *>(), g ^ 0x15, bo->size()); bo->sync(XCL_BO_SYNC_BO_TO_DEVICE); }
        }
        std::fill(o_codes.begin(), o_codes.end(), (uint8_t)0xEE);
        std::fill(o_ti.begin(), o_ti.end(), (idx_h)-7); std::fill(o_tj.begin(), o_tj.end(), (idx_h)-7);
        if (refill) fill_all();
    };
    std::vector<double> t_pipe;
    std::vector<std::pair<int, std::vector<double>>> t_conv;
    if (!no_pipe) {
        for (int r = 0; r < pipe_reps; r++) {
            if (!no_scribble) scribble(true);
            t_pipe.push_back(pipe_pass(io_threads, false)); check(parsed_bo(), "pipe");
            if (trace && r == pipe_reps / 2) {
                std::sort(tr.begin(), tr.end());
                std::fprintf(stderr, "PIPE_TRACE pass %d (ms; h/H = H2D begin/end, k/K = kernel start/done, d/D = D2H begin/end)\n", r);
                for (auto &e : tr) std::fprintf(stderr, "  %8.3f %c %d\n", 1e3 * std::get<0>(e), std::get<1>(e), std::get<2>(e));
            }
        }
        for (int T : convs) {
            std::vector<double> v;
            for (int r = 0; r < pipe_reps; r++) { if (!no_scribble) scribble(false); v.push_back(pipe_pass(T, true)); check(parsed_conv(), "conv"); }
            t_conv.emplace_back(T, v);
        }
    }
    auto med = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v.empty() ? 0.0 : v[v.size() / 2]; };
    const double tk = med(t_kern), te = med(t_e2e);
    double cells = 0;
    for (auto &p : pairs) cells += (double)p.first.size() * p.second.size();
    auto arr = [](const std::vector<double> &v) { std::string s = "["; for (size_t i = 0; i < v.size(); i++) { char b[32]; std::snprintf(b, sizeof b, "%s%.6f", i ? ", " : "", v[i]); s += b; } return s + "]"; };
    std::printf("{\"host\": \"host_gl_io_evloop\", \"io\": \"fast_io\", \"pk_in\": %d, \"pk_out\": %d, \"mode\": \"%s\", \"pin\": \"%s\", \"io_pin\": \"%s\",\n",
                PK_IN, PK_OUT, mode.c_str(), pin.c_str(), io_pin.c_str());
    std::printf(" \"verify_passes\": %d, \"verify_bad\": %d, \"verify_mode\": \"parsed\",\n", verify_passes, verify_bad);
    std::printf(" \"pairs\": %d, \"batches\": %d, \"kb\": %d, \"kb_req\": %d, \"nk\": %d, \"nb\": %d, \"inflight\": %d, \"reps\": %d, \"pipe_reps\": %d, \"io_threads\": %d,\n",
                npairs, nbatch, kb, kb_req, nk, NB, inflight, reps, pipe_reps, io_threads);
    std::printf(" \"bytes_per_pair_serial_in\": %.1f, \"bytes_per_pair_serial_out\": %.1f, \"bytes_per_pair_pipe_in\": %.1f, \"bytes_per_pair_pipe_out\": %.1f,\n",
                (double)bytes_in_whole / npairs, (double)bytes_out_whole / npairs, bytes_in_call_pp, bytes_out_call_pp);
    if (bw_probe) std::printf(" \"bw_h2d_GBps\": %.3f, \"bw_d2h_GBps\": %.3f, \"bw_duplex_s\": %.6f, \"bw_duplex_GBps\": %.3f,\n",
                              bw_h2d, bw_d2h, bw_dup_s, (bytes_in_whole + bytes_out_whole) / bw_dup_s / 1e9);
    std::printf(" \"kernel_s\": %s, \"e2e_s\": %s,\n", arr(t_kern).c_str(), arr(t_e2e).c_str());
    std::printf(" \"e2e_in_median_s\": %.6f, \"e2e_run_median_s\": %.6f, \"e2e_out_median_s\": %.6f,\n", med(t_in), med(t_run), med(t_out));
    std::printf(" \"host_pack_all_1t_s\": %.6f, \"host_unpack_all_1t_s\": %.6f,\n", host_pack_s, host_unpack_s);
    std::printf(" \"kernel_median_s\": %.6f, \"e2e_median_s\": %.6f,\n", tk, te);
    if (!no_pipe) {
        std::printf(" \"pipe_s\": %s, \"pipe_median_s\": %.6f, \"aligns_per_s_e2e_pipe\": %.1f,\n", arr(t_pipe).c_str(), med(t_pipe), npairs / med(t_pipe));
        for (auto &tc : t_conv)
            std::printf(" \"conv_t%d_s\": %s, \"aligns_per_s_e2e_conv_t%d\": %.1f,\n", tc.first, arr(tc.second).c_str(), tc.first, npairs / med(tc.second));
    }
    std::printf(" \"aligns_per_s_kernel\": %.1f, \"aligns_per_s_e2e\": %.1f, \"gcups_kernel\": %.4f, \"gcups_e2e\": %.4f}\n",
                npairs / tk, npairs / te, cells / tk / 1e9, cells / te / 1e9);
    return 0;
}
