// Diagnostic host: where does the ~20% overlapped end-to-end gap come from?
// usage: host design.xclbin in.bin out.bin [iterations]   (in.bin.meta next to in.bin)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>
#include "xrt/xrt_bo.h"
#include "xrt/xrt_device.h"
#include "xrt/xrt_kernel.h"

using clk = std::chrono::steady_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }

static void pmemcpy(char *d, const char *s, size_t n, int T)
{
    if (T <= 1) { std::memcpy(d, s, n); return; }
    std::vector<std::thread> th;
    size_t chunk = (n / T + 63) & ~(size_t)63;
    for (int t = 0; t < T; t++) {
        size_t o = (size_t)t * chunk;
        if (o >= n) break;
        size_t l = std::min(chunk, n - o);
        th.emplace_back([=] { std::memcpy(d + o, s + o, l); });
    }
    for (auto &x : th) x.join();
}

int main(int argc, char **argv)
{
    if (argc < 4) { std::fprintf(stderr, "usage\n"); return 2; }
    int iters = argc > 4 ? std::atoi(argv[4]) : 20;
    std::ifstream fi(argv[2], std::ios::binary);
    std::vector<char> in((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    long nbeats = 0, resbeats = 0, npairs = 0;
    double cells = 0;
    std::string meta = std::string(argv[2]) + ".meta";
    FILE *m = std::fopen(meta.c_str(), "r");
    if (!m || std::fscanf(m, "%ld %ld %ld %lf", &nbeats, &resbeats, &npairs, &cells) != 4) { std::fprintf(stderr, "meta\n"); return 1; }
    std::fclose(m);
    size_t outbytes = (size_t)resbeats * 64;
    auto device = xrt::device(0);
    auto uuid = device.load_xclbin(argv[1]);
    auto mm2s = xrt::kernel(device, uuid, "nw_mm2s");
    auto s2mm = xrt::kernel(device, uuid, "nw_s2mm");
    const int NB = 3;
    std::vector<xrt::bo> bi, bo;
    for (int k = 0; k < NB + 2; k++) {  // sets 0..2 for kernel, 3..4 spare for copy-traffic tests
        bi.emplace_back(device, in.size(), mm2s.group_id(0));
        bo.emplace_back(device, outbytes, s2mm.group_id(0));
        std::memcpy(bi[k].map<char *>(), in.data(), in.size());
        std::memset(bo[k].map<char *>(), 0, outbytes);
        bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        bo[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
    }
    std::printf("diag: %ld pairs, in %.1f MB, out %.1f MB, %d iterations\n", npairs, in.size() / 1e6, outbytes / 1e6, iters);
    auto rep = [&](const char *name, double per) {
        std::printf("RESULT %-58s %8.3f ms/batch  %7.1f GCUPS-equiv\n", name, per * 1e3, cells / per / 1e9);
        std::fflush(stdout);
    };
    auto run1 = [&](int k) {
        auto a = s2mm(bo[k], (unsigned)resbeats, nullptr);
        auto b = mm2s(bi[k], (unsigned)nbeats, nullptr);
        b.wait();
        a.wait();
    };

    // T1 kernel alone
    {
        run1(0);
        double best = 1e30, tot = 0;
        for (int i = 0; i < iters; i++) {
            auto t0 = clk::now();
            run1(0);
            double s = secs(t0, clk::now());
            tot += s;
            best = std::min(best, s);
        }
        rep("T1 kernel alone, best", best);
        rep("T1 kernel alone, mean", tot / iters);
    }
    // T2 kernels back to back, 2 in flight, no copies
    {
        std::vector<xrt::run> ra(iters), rb(iters);
        auto L = [&](int i) {
            int k = i % NB;
            ra[i] = s2mm(bo[k], (unsigned)resbeats, nullptr);
            rb[i] = mm2s(bi[k], (unsigned)nbeats, nullptr);
        };
        auto t0 = clk::now();
        L(0);
        if (iters > 1) L(1);
        for (int i = 0; i < iters; i++) {
            rb[i].wait();
            ra[i].wait();
            if (i + 2 < iters) L(i + 2);
        }
        rep("T2 kernels queued 2 ahead, no copies", secs(t0, clk::now()) / iters);
    }
    // T3 DMA copies only
    {
        auto t0 = clk::now();
        for (int i = 0; i < iters; i++) bi[3].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        rep("T3a H2D DMA only (input size)", secs(t0, clk::now()) / iters);
        t0 = clk::now();
        for (int i = 0; i < iters; i++) bo[3].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        rep("T3b D2H DMA only (output size)", secs(t0, clk::now()) / iters);
        t0 = clk::now();
        std::thread th([&] { for (int i = 0; i < iters; i++) bi[3].sync(XCL_BO_SYNC_BO_TO_DEVICE); });
        for (int i = 0; i < iters; i++) bo[4].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        th.join();
        rep("T3c H2D and D2H DMA at the same time", secs(t0, clk::now()) / iters);
    }
    // T4 host memcpy alone
    {
        std::vector<char> tmp_in(in.size()), tmp_out(outbytes);
        for (int T : {1, 4}) {
            auto t0 = clk::now();
            for (int i = 0; i < iters; i++) {
                pmemcpy(bi[3].map<char *>(), in.data(), in.size(), T);
                pmemcpy(tmp_out.data(), bo[3].map<char *>(), outbytes, T);
            }
            char nm[96];
            std::snprintf(nm, sizeof nm, "T4 host memcpy in+out, %d thread(s)", T);
            rep(nm, secs(t0, clk::now()) / iters);
        }
    }
    // T5 kernel while spare buffers are copied in the background
    {
        std::atomic<bool> stop(false);
        std::thread a([&] { while (!stop) bi[3].sync(XCL_BO_SYNC_BO_TO_DEVICE); });
        std::thread b([&] { while (!stop) bo[4].sync(XCL_BO_SYNC_BO_FROM_DEVICE); });
        double best = 1e30, tot = 0;
        for (int i = 0; i < iters; i++) {
            auto t0 = clk::now();
            run1(0);
            double s = secs(t0, clk::now());
            tot += s;
            best = std::min(best, s);
        }
        stop = true;
        a.join();
        b.join();
        rep("T5 kernel under background H2D+D2H DMA, best", best);
        rep("T5 kernel under background H2D+D2H DMA, mean", tot / iters);
    }
    // T6 pipelined end to end: staging thread + queue-ahead + drain thread
    std::vector<char> outh(outbytes);
    for (int mode = 0; mode < 3; mode++) {
        int T = mode == 2 ? 4 : 1;
        bool cp = mode != 0;
        for (int k = 0; k < NB; k++) { std::memset(bo[k].map<char *>(), 0, outbytes); bo[k].sync(XCL_BO_SYNC_BO_TO_DEVICE); }
        std::vector<xrt::run> ra(iters), rb(iters);
        auto stage = [&](int k) {
            if (cp) pmemcpy(bi[k].map<char *>(), in.data(), in.size(), T);
            bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        };
        auto L = [&](int i) {
            int k = i % NB;
            ra[i] = s2mm(bo[k], (unsigned)resbeats, nullptr);
            rb[i] = mm2s(bi[k], (unsigned)nbeats, nullptr);
        };
        auto drain = [&](int k) {
            bo[k].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
            if (cp) pmemcpy(outh.data(), bo[k].map<char *>(), outbytes, T);
        };
        std::thread dr;
        auto t0 = clk::now();
        stage(0);
        L(0);
        if (iters > 1) { stage(1); L(1); }
        for (int i = 0; i < iters; i++) {
            rb[i].wait();
            ra[i].wait();
            if (dr.joinable()) dr.join();
            dr = std::thread(drain, i % NB);
            if (i + 2 < iters) {
                std::thread st(stage, (i + 2) % NB);
                st.join();
                L(i + 2);
            }
        }
        dr.join();
        double per = secs(t0, clk::now()) / iters;
        const char *nm[3] = {"T6a pipelined, DMA only (no host memcpy)", "T6b pipelined, host memcpy 1 thread", "T6c pipelined, host memcpy 4 threads"};
        rep(nm[mode], per);
        if (mode == 2) {
            int last = (iters - 1) % NB;
            std::ofstream fo(argv[3], std::ios::binary);
            fo.write(bo[last].map<char *>(), (std::streamsize)outbytes);
            std::ofstream fo2(std::string(argv[3]) + ".host", std::ios::binary);
            fo2.write(outh.data(), (std::streamsize)outbytes);
        }
    }
    return 0;
}
