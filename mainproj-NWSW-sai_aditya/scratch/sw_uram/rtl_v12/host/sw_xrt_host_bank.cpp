// Does background DMA slow the kernel less when it targets other HBM banks?
// usage: host design.xclbin in.bin out.bin [iterations]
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
int main(int argc, char **argv)
{
    int iters = argc > 4 ? std::atoi(argv[4]) : 20;
    std::ifstream fi(argv[2], std::ios::binary);
    std::vector<char> in((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    long nbeats = 0, resbeats = 0, npairs = 0; double cells = 0;
    FILE *m = std::fopen((std::string(argv[2]) + ".meta").c_str(), "r");
    if (!m || std::fscanf(m, "%ld %ld %ld %lf", &nbeats, &resbeats, &npairs, &cells) != 4) return 1;
    std::fclose(m);
    size_t outbytes = (size_t)resbeats * 64;
    auto device = xrt::device(0);
    auto uuid = device.load_xclbin(argv[1]);
    auto mm2s = xrt::kernel(device, uuid, "nw_mm2s");
    auto s2mm = xrt::kernel(device, uuid, "nw_s2mm");
    int gi = mm2s.group_id(0), go = s2mm.group_id(0);
    std::printf("group ids: mm2s.in %d, s2mm.out %d\n", gi, go);
    auto bi = xrt::bo(device, in.size(), gi);
    auto bo = xrt::bo(device, outbytes, go);
    std::memcpy(bi.map<char *>(), in.data(), in.size());
    std::memset(bo.map<char *>(), 0, outbytes);
    bi.sync(XCL_BO_SYNC_BO_TO_DEVICE);
    bo.sync(XCL_BO_SYNC_BO_TO_DEVICE);
    auto run1 = [&] {
        auto a = s2mm(bo, (unsigned)resbeats, nullptr);
        auto b = mm2s(bi, (unsigned)nbeats, nullptr);
        b.wait(); a.wait();
    };
    run1();
    auto kern = [&](const char *name) {
        double best = 1e30, tot = 0;
        for (int i = 0; i < iters; i++) {
            auto t0 = clk::now(); run1(); double s = secs(t0, clk::now());
            tot += s; best = std::min(best, s);
        }
        std::printf("RESULT %-52s kernel best %7.3f ms, mean %7.3f ms\n", name, best * 1e3, tot / iters * 1e3);
        std::fflush(stdout);
    };
    kern("no background DMA");
    struct C { int dh, dd; bool h2d, d2h; };  // bank offsets for H2D / D2H spare buffers
    std::vector<C> cs = {{0, 1, true, false}, {1, 1, true, false}, {1, 0, true, true}, {0, 0, true, false}, {0, 1, true, false}, {1, 1, true, false}, {0, 0, true, false}};
    for (auto c : cs) {
        char nm[96];
        std::snprintf(nm, sizeof nm, "bg H2D=%s(grp %d) D2H=%s(grp %d)", c.h2d ? "on" : "off", c.dh, c.d2h ? "on" : "off", c.dd);
        try {
            xrt::bo sh(device, in.size(), c.dh), sd(device, outbytes, c.dd);
            std::memset(sh.map<char *>(), 1, in.size());
            std::atomic<bool> stop(false);
            std::thread a([&] { if (c.h2d) while (!stop) sh.sync(XCL_BO_SYNC_BO_TO_DEVICE); });
            std::thread b([&] { if (c.d2h) while (!stop) sd.sync(XCL_BO_SYNC_BO_FROM_DEVICE); });
            kern(nm);
            stop = true; a.join(); b.join();
        } catch (const std::exception &e) {
            std::printf("RESULT %-52s alloc/run failed: %s\n", nm, e.what());
        }
    }
    try {
        auto bi2 = xrt::bo(device, in.size(), 1);
        std::memcpy(bi2.map<char *>(), in.data(), in.size());
        bi2.sync(XCL_BO_SYNC_BO_TO_DEVICE);
        auto a = s2mm(bo, (unsigned)resbeats, nullptr);
        auto b = mm2s(bi2, (unsigned)nbeats, nullptr);
        b.wait(); a.wait();
        std::printf("RESULT kernel ran with input buffer in group 1: ok\n");
    } catch (const std::exception &e) { std::printf("RESULT kernel with input in group 1 failed: %s\n", e.what()); }
    return 0;
}
