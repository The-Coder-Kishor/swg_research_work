// Final SW host (2026-11-27): kernel-only queued and pipelined overlapped end to end.
// Pipeline: 3 device buffer sets, next kernel queued before the current one ends,
// output DMA on a second thread, input DMA for batch i+2 after batch i ends.
// Input is staged once into the device-mapped buffers (no per-batch host memcpy).
// usage: host design.xclbin in.bin out.bin [iterations] [repeats]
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
    if (argc < 4) { std::fprintf(stderr, "usage: %s design.xclbin in.bin out.bin [iterations] [repeats]\n", argv[0]); return 2; }
    int iters = argc > 4 ? std::atoi(argv[4]) : 40;
    int reps = argc > 5 ? std::atoi(argv[5]) : 3;
    std::ifstream fi(argv[2], std::ios::binary);
    std::vector<char> in((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    long nbeats = 0, resbeats = 0, npairs = 0; double cells = 0;
    FILE *m = std::fopen((std::string(argv[2]) + ".meta").c_str(), "r");
    if (!m || std::fscanf(m, "%ld %ld %ld %lf", &nbeats, &resbeats, &npairs, &cells) != 4) { std::fprintf(stderr, "meta\n"); return 1; }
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
    }
    std::printf("host: %ld pairs, %.0f cells, %d batches per run, %d runs\n", npairs, cells, iters, reps);
    std::vector<xrt::run> ra(iters), rb(iters);
    auto L = [&](int i) {
        int k = i % NB;
        ra[i] = s2mm(bo[k], (unsigned)resbeats, nullptr);
        rb[i] = mm2s(bi[k], (unsigned)nbeats, nullptr);
    };
    for (int r = 0; r < reps; r++) {
        for (int k = 0; k < NB; k++) bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        auto t0 = clk::now();
        L(0);
        if (iters > 1) L(1);
        for (int i = 0; i < iters; i++) {
            rb[i].wait(); ra[i].wait();
            if (i + 2 < iters) L(i + 2);
        }
        double per = secs(t0, clk::now()) / iters;
        std::printf("host: run %d kernel only, queued: %.6f s per batch, %.2f GCUPS\n", r, per, cells / per / 1e9);
    }
    for (int r = 0; r < reps; r++) {
        for (int k = 0; k < NB; k++) { std::memset(bo[k].map<char *>(), 0, outbytes); bo[k].sync(XCL_BO_SYNC_BO_TO_DEVICE); }
        std::thread dr;
        auto t0 = clk::now();
        bi[0].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(0);
        if (iters > 1) { bi[1].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(1); }
        for (int i = 0; i < iters; i++) {
            rb[i].wait(); ra[i].wait();
            if (dr.joinable()) dr.join();
            dr = std::thread([&, i] { bo[i % NB].sync(XCL_BO_SYNC_BO_FROM_DEVICE); });
            if (i + 2 < iters) { bi[(i + 2) % NB].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(i + 2); }
        }
        dr.join();
        double per = secs(t0, clk::now()) / iters;
        std::printf("host: run %d overlapped end to end (input and output DMA every batch): %.6f s per batch, %.2f GCUPS\n", r, per, cells / per / 1e9);
        if (r == reps - 1) {
            std::ofstream fo(argv[3], std::ios::binary);
            fo.write(bo[(iters - 1) % NB].map<char *>(), (std::streamsize)outbytes);
        }
    }
    return 0;
}
