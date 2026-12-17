// SW host for the r13 xclbin (mm2s.in on HBM[0:1], s2mm.out on HBM[2:3]).
// Input buffers ping-pong between HBM[0] and HBM[1], output buffers between HBM[2] and HBM[3],
// so the input copy for batch i+2 never lands in the bank the kernel is reading (batch i+1).
// usage: host design.xclbin in.bin out.bin [iterations] [repeats] [replicate]
//   replicate R: the batch is in.bin repeated R times (in.bin must be a whole packed stream).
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
    if (argc < 4) { std::fprintf(stderr, "usage: %s design.xclbin in.bin out.bin [iterations] [repeats] [replicate]\n", argv[0]); return 2; }
    int iters = argc > 4 ? std::atoi(argv[4]) : 40;
    int reps = argc > 5 ? std::atoi(argv[5]) : 3;
    int R = argc > 6 ? std::atoi(argv[6]) : 1;
    std::ifstream fi(argv[2], std::ios::binary);
    std::vector<char> one((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    long nbeats = 0, resbeats = 0, npairs = 0; double cells = 0;
    FILE *m = std::fopen((std::string(argv[2]) + ".meta").c_str(), "r");
    if (!m || std::fscanf(m, "%ld %ld %ld %lf", &nbeats, &resbeats, &npairs, &cells) != 4) { std::fprintf(stderr, "meta\n"); return 1; }
    std::fclose(m);
    nbeats *= R; resbeats *= R; npairs *= R; cells *= R;
    size_t inbytes = one.size() * (size_t)R, outbytes = (size_t)resbeats * 64;

    auto device = xrt::device(0);
    auto uuid = device.load_xclbin(argv[1]);
    auto mm2s = xrt::kernel(device, uuid, "nw_mm2s");
    auto s2mm = xrt::kernel(device, uuid, "nw_s2mm");
    std::printf("host: group ids mm2s.in %d, s2mm.out %d\n", mm2s.group_id(0), s2mm.group_id(0));

    // memory indices of HBM[0..3]; on this platform HBM[k] is index k (checked by address below)
    const int in_bank[2] = {0, 1}, out_bank[2] = {2, 3};
    std::vector<xrt::bo> bi, bo;
    for (int k = 0; k < 2; k++) {
        bi.emplace_back(device, inbytes, xrt::bo::flags::normal, (xrt::memory_group)in_bank[k]);
        bo.emplace_back(device, outbytes, xrt::bo::flags::normal, (xrt::memory_group)out_bank[k]);
        std::printf("host: set %d input HBM[%d] addr 0x%llx, output HBM[%d] addr 0x%llx\n", k,
                    in_bank[k], (unsigned long long)bi[k].address(), out_bank[k], (unsigned long long)bo[k].address());
        char *p = bi[k].map<char *>();
        for (int r = 0; r < R; r++) std::memcpy(p + (size_t)r * one.size(), one.data(), one.size());
    }
    std::printf("host: %ld pairs, %.0f cells, input %.1f MB, output %.1f MB, %d batches per run, %d runs\n",
                npairs, cells, inbytes / 1e6, outbytes / 1e6, iters, reps);
    std::fflush(stdout);

    std::vector<xrt::run> ra(iters), rb(iters);
    auto L = [&](int i) {
        int k = i % 2;
        ra[i] = s2mm(bo[k], (unsigned)resbeats, nullptr);
        rb[i] = mm2s(bi[k], (unsigned)nbeats, nullptr);
    };
    auto W = [&](int i) {
        if (rb[i].wait(std::chrono::milliseconds(60000)) == ERT_CMD_STATE_TIMEOUT ||
            ra[i].wait(std::chrono::milliseconds(60000)) == ERT_CMD_STATE_TIMEOUT) {
            std::fprintf(stderr, "host: batch %d timed out\n", i);
            std::exit(3);
        }
    };
    for (int k = 0; k < 2; k++) bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
    for (int r = 0; r < reps; r++) {
        auto t0 = clk::now();
        L(0);
        if (iters > 1) L(1);
        for (int i = 0; i < iters; i++) {
            W(i);
            if (i + 2 < iters) L(i + 2);
        }
        double per = secs(t0, clk::now()) / iters;
        std::printf("host: run %d kernel only, queued: %.6f s per batch, %.2f GCUPS\n", r, per, cells / per / 1e9);
        std::fflush(stdout);
    }
    for (int r = 0; r < reps; r++) {
        for (int k = 0; k < 2; k++) { std::memset(bo[k].map<char *>(), 0, outbytes); bo[k].sync(XCL_BO_SYNC_BO_TO_DEVICE); }
        auto t0 = clk::now();
        bi[0].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(0);
        if (iters > 1) { bi[1].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(1); }
        for (int i = 0; i < iters; i++) {
            W(i);
            // batch i is done: copy its output out while the input of batch i+2 goes into the
            // bank batch i used (batch i+1 is reading the other bank).
            std::thread dr([&, i] { bo[i % 2].sync(XCL_BO_SYNC_BO_FROM_DEVICE); });
            if (i + 2 < iters) bi[i % 2].sync(XCL_BO_SYNC_BO_TO_DEVICE);
            dr.join();
            if (i + 2 < iters) L(i + 2);
        }
        double per = secs(t0, clk::now()) / iters;
        std::printf("host: run %d overlapped end to end (input and output DMA every batch): %.6f s per batch, %.2f GCUPS\n", r, per, cells / per / 1e9);
        std::fflush(stdout);
        if (r == reps - 1) {
            std::ofstream fo(argv[3], std::ios::binary);
            fo.write(bo[(iters - 1) % 2].map<char *>(), (std::streamsize)outbytes);
        }
    }
    return 0;
}
