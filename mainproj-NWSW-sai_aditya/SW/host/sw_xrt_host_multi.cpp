// (identical to NW/host/nw_xrt_host_multi.cpp: the SW and NW kernels use the same mm2s/s2mm movers)
// Multi-set host: one card job measures and records several packed input sets in turn.
// Same measurement as nw_xrt_host_ov5.cpp (queued kernel-only runs, then overlapped end-to-end runs with
// input and output DMA every batch); the bank ping-pong is unchanged.
//
// usage: host design.xclbin iterations repeats power in1.bin R1 out1.bin [in2.bin R2 out2.bin ...]
//   iterations  batches per run (40 in all earlier results)    repeats  runs per set (3)
//   power       1: after the last set, keep the card busy with queued batches while three `xbutil examine -r electrical` readings are taken and printed
//   inK.bin     packed input set (with inK.bin.meta next to it)   RK  the set is repeated RK times inside one batch
//   outK.bin    file for the results of the last batch of the last overlapped run, or "-" to not save them
// Output of one set: 128 bytes per pair, so keep the sum of the saved outputs of one job below about 70 MB.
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

static std::atomic<bool> probe_done(false);

static void power_probe()
{
    std::string xb = std::getenv("XILINX_XRT") ? std::string(std::getenv("XILINX_XRT")) + "/bin/xbutil" : "/opt/xilinx/xrt/bin/xbutil";
    for (int k = 0; k < 3; k++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        FILE *p = popen(("timeout 15 " + xb + " examine -d 0000:02:00.1 -r electrical 2>&1").c_str(), "r");
        if (!p) { std::printf("host: xbutil not available\n"); break; }
        char line[512];
        while (std::fgets(line, sizeof line, p)) std::printf("host: xbutil[%d]: %s", k, line);
        pclose(p);
    }
    std::fflush(stdout);
    probe_done = true;
}

static int run_set(xrt::device &device, xrt::kernel &mm2s, xrt::kernel &s2mm, const std::string &in, int R,
                   const std::string &outname, int iters, int reps, bool power)
{
    std::ifstream fi(in, std::ios::binary);
    std::vector<char> one((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    long nbeats = 0, resbeats = 0, npairs = 0; double cells = 0;
    FILE *m = std::fopen((in + ".meta").c_str(), "r");
    if (one.empty() || !m || std::fscanf(m, "%ld %ld %ld %lf", &nbeats, &resbeats, &npairs, &cells) != 4) { std::fprintf(stderr, "host: cannot read %s or its meta\n", in.c_str()); return 1; }
    std::fclose(m);
    if (R > 1 && (long)one.size() != nbeats * 16 && (long)one.size() != nbeats * 32) {   // beat is 16 B (SW) or 32 B (NW)
        std::fprintf(stderr, "host: %s: file size %zu is not nbeats x beat size (padding), it cannot be repeated %d times\n", in.c_str(), one.size(), R);
        return 1;
    }
    nbeats *= R; resbeats *= R; npairs *= R; cells *= R;
    size_t inbytes = one.size() * (size_t)R, outbytes = (size_t)resbeats * 64;
    std::string name = in.substr(in.find_last_of("/\\") == std::string::npos ? 0 : in.find_last_of("/\\") + 1);

    const int in_bank[2] = {0, 1}, out_bank[2] = {2, 3};
    std::vector<xrt::bo> bi, bo;
    for (int k = 0; k < 2; k++) {
        bi.emplace_back(device, inbytes, xrt::bo::flags::normal, (xrt::memory_group)in_bank[k]);
        bo.emplace_back(device, outbytes, xrt::bo::flags::normal, (xrt::memory_group)out_bank[k]);
        char *p = bi[k].map<char *>();
        for (int r = 0; r < R; r++) std::memcpy(p + (size_t)r * one.size(), one.data(), one.size());
    }
    std::printf("host: set %s: %ld pairs, %.0f cells, input %.1f MB, output %.1f MB, %d batches per run, %d runs\n",
                name.c_str(), npairs, cells, inbytes / 1e6, outbytes / 1e6, iters, reps);
    std::fflush(stdout);

    auto L = [&](std::vector<xrt::run> &ra, std::vector<xrt::run> &rb, int i) {
        int k = i % 2;
        ra[i] = s2mm(bo[k], (unsigned)resbeats, nullptr);
        rb[i] = mm2s(bi[k], (unsigned)nbeats, nullptr);
    };
    auto W = [&](std::vector<xrt::run> &ra, std::vector<xrt::run> &rb, int i) {
        if (rb[i].wait(std::chrono::milliseconds(60000)) == ERT_CMD_STATE_TIMEOUT ||
            ra[i].wait(std::chrono::milliseconds(60000)) == ERT_CMD_STATE_TIMEOUT) {
            std::fprintf(stderr, "host: set %s batch %d timed out\n", name.c_str(), i);
            std::exit(3);
        }
    };
    auto queued = [&](int n) {   // kernel only, queued two ahead
        std::vector<xrt::run> ra(n), rb(n);
        L(ra, rb, 0);
        if (n > 1) L(ra, rb, 1);
        for (int i = 0; i < n; i++) { W(ra, rb, i); if (i + 2 < n) L(ra, rb, i + 2); }
    };
    std::vector<xrt::run> ra(iters), rb(iters);
    for (int k = 0; k < 2; k++) bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
    for (int r = 0; r < reps; r++) {
        auto t0 = clk::now();
        queued(iters);
        double per = secs(t0, clk::now()) / iters;
        std::printf("host: set %s run %d kernel only, queued: %.6f s per batch, %.2f GCUPS\n", name.c_str(), r, per, cells / per / 1e9);
        std::fflush(stdout);
    }
    for (int r = 0; r < reps; r++) {
        for (int k = 0; k < 2; k++) { std::memset(bo[k].map<char *>(), 0, outbytes); bo[k].sync(XCL_BO_SYNC_BO_TO_DEVICE); }
        auto t0 = clk::now();
        bi[0].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(ra, rb, 0);
        if (iters > 1) { bi[1].sync(XCL_BO_SYNC_BO_TO_DEVICE); L(ra, rb, 1); }
        for (int i = 0; i < iters; i++) {
            W(ra, rb, i);
            std::thread dr([&, i] { bo[i % 2].sync(XCL_BO_SYNC_BO_FROM_DEVICE); });
            if (i + 2 < iters) bi[i % 2].sync(XCL_BO_SYNC_BO_TO_DEVICE);
            dr.join();
            if (i + 2 < iters) L(ra, rb, i + 2);
        }
        double per = secs(t0, clk::now()) / iters;
        std::printf("host: set %s run %d overlapped end to end (input and output DMA every batch): %.6f s per batch, %.2f GCUPS\n", name.c_str(), r, per, cells / per / 1e9);
        std::fflush(stdout);
        if (r == reps - 1 && outname != "-") {
            std::ofstream fo(outname, std::ios::binary);
            fo.write(bo[(iters - 1) % 2].map<char *>(), (std::streamsize)outbytes);
            std::printf("host: set %s: wrote %s (%.1f MB)\n", name.c_str(), outname.c_str(), outbytes / 1e6);
        }
    }
    if (power) {
        // keep the card busy with the same batches until the probe thread has taken its three readings
        std::thread pw(power_probe);
        auto t0 = clk::now();
        long nb = 0;
        while (!probe_done && secs(t0, clk::now()) < 60.0) { queued(iters); nb += iters; }
        double per = secs(t0, clk::now()) / (nb ? nb : 1);
        std::printf("host: set %s power loop, %ld batches queued while xbutil ran: %.6f s per batch, %.2f GCUPS\n", name.c_str(), nb, per, cells / per / 1e9);
        pw.join();
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 8 || (argc - 5) % 3 != 0) {
        std::fprintf(stderr, "usage: %s design.xclbin iterations repeats power in1.bin R1 out1.bin [in2.bin R2 out2.bin ...]\n", argv[0]);
        return 2;
    }
    int iters = std::atoi(argv[2]), reps = std::atoi(argv[3]), power = std::atoi(argv[4]);
    auto device = xrt::device(0);
    auto uuid = device.load_xclbin(argv[1]);
    auto mm2s = xrt::kernel(device, uuid, "nw_mm2s");
    auto s2mm = xrt::kernel(device, uuid, "nw_s2mm");
    int nsets = (argc - 5) / 3;
    for (int s = 0; s < nsets; s++) {
        const char *in = argv[5 + 3 * s], *out = argv[7 + 3 * s];
        int R = std::atoi(argv[6 + 3 * s]);
        if (run_set(device, mm2s, s2mm, in, R, out, iters, reps, power && s == nsets - 1)) return 1;
    }
    std::printf("host: all sets done\n");
    return 0;
}
