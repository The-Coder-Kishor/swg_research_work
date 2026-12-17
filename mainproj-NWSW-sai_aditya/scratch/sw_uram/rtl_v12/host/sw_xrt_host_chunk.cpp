// Chunked, paced copies in a pipelined loop: does spreading DMA over the kernel's runtime hide it?
// usage: host design.xclbin in.bin out.bin [iterations]
#include <algorithm>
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
    const int NB = 3;
    std::vector<xrt::bo> bi, bo;
    for (int k = 0; k < NB; k++) {
        bi.emplace_back(device, in.size(), mm2s.group_id(0));
        bo.emplace_back(device, outbytes, s2mm.group_id(0));
        std::memcpy(bi[k].map<char *>(), in.data(), in.size());
        bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
    }
    struct Cfg { size_t chunk; double spread_ms; };
    std::vector<Cfg> cfgs = {{0, 0}, {4u << 20, 8}, {1u << 20, 8}, {256u << 10, 8}, {1u << 20, 5}, {1u << 20, 10}};
    // paced sync of a whole bo in chunks, spread over spread_ms
    auto psync = [&](xrt::bo &b, size_t total, xclBOSyncDirection dir, const Cfg &c) {
        if (!c.chunk) { b.sync(dir); return; }
        size_t n = (total + c.chunk - 1) / c.chunk;
        auto t0 = clk::now();
        for (size_t j = 0; j < n; j++) {
            size_t off = j * c.chunk, len = std::min(c.chunk, total - off);
            b.sync(dir, len, off);
            std::this_thread::sleep_until(t0 + std::chrono::duration<double, std::milli>(c.spread_ms * (j + 1) / n));
        }
    };
    for (size_t ci = 0; ci < cfgs.size(); ci++) {
        Cfg c = cfgs[ci];
        for (int k = 0; k < NB; k++) { std::memset(bo[k].map<char *>(), 0, outbytes); bo[k].sync(XCL_BO_SYNC_BO_TO_DEVICE); }
        std::vector<xrt::run> ra(iters), rb(iters);
        auto L = [&](int i) {
            int k = i % NB;
            ra[i] = s2mm(bo[k], (unsigned)resbeats, nullptr);
            rb[i] = mm2s(bi[k], (unsigned)nbeats, nullptr);
        };
        std::thread dr;
        auto t0 = clk::now();
        L(0);
        if (iters > 1) L(1);
        for (int i = 0; i < iters; i++) {
            rb[i].wait(); ra[i].wait();
            if (dr.joinable()) dr.join();
            dr = std::thread([&, i] { psync(bo[i % NB], outbytes, XCL_BO_SYNC_BO_FROM_DEVICE, c); });
            if (i + 2 < iters) { psync(bi[(i + 2) % NB], in.size(), XCL_BO_SYNC_BO_TO_DEVICE, c); L(i + 2); }
        }
        dr.join();
        double per = secs(t0, clk::now()) / iters;
        std::printf("RESULT chunk %7zu KB spread %4.1f ms: %8.3f ms/batch  %7.1f GCUPS\n", c.chunk >> 10, c.spread_ms, per * 1e3, cells / per / 1e9);
        std::fflush(stdout);
        if (ci == 2) {
            std::ofstream fo(argv[3], std::ios::binary);
            fo.write(bo[(iters - 1) % NB].map<char *>(), (std::streamsize)outbytes);
        }
    }
    return 0;
}
