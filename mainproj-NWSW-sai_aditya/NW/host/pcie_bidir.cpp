// PCIe bandwidth test: host->card, card->host, and both at once.
// usage: pcie_bidir design.xclbin
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include "xrt/xrt_bo.h"
#include "xrt/xrt_device.h"
using clk = std::chrono::steady_clock;
static double secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); }
int main(int argc, char **argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: %s design.xclbin\n", argv[0]); return 2; }
    const size_t IN = 166400000, OUT = 133120000;
    const int N = 20;
    auto device = xrt::device(0);
    auto uuid = device.load_xclbin(argv[1]);
    xrt::bo bi(device, IN, xrt::bo::flags::normal, (xrt::memory_group)0);
    xrt::bo bo(device, OUT, xrt::bo::flags::normal, (xrt::memory_group)2);
    std::memset(bi.map<char *>(), 0x5a, IN);
    std::memset(bo.map<char *>(), 0x3c, OUT);
    bi.sync(XCL_BO_SYNC_BO_TO_DEVICE);
    bo.sync(XCL_BO_SYNC_BO_TO_DEVICE);
    auto h2d = [&] { for (int i = 0; i < N; i++) bi.sync(XCL_BO_SYNC_BO_TO_DEVICE); };
    auto d2h = [&] { for (int i = 0; i < N; i++) bo.sync(XCL_BO_SYNC_BO_FROM_DEVICE); };
    for (int rep = 0; rep < 3; rep++) {
        auto t0 = clk::now(); h2d(); auto t1 = clk::now();
        d2h(); auto t2 = clk::now();
        std::thread a(h2d), b(d2h);
        a.join(); b.join();
        auto t3 = clk::now();
        double gin = (double)IN * N / secs(t0, t1) / 1e9, gout = (double)OUT * N / secs(t1, t2) / 1e9;
        double both = secs(t2, t3);
        std::printf("pcie rep %d: H2D alone %.2f GB/s, D2H alone %.2f GB/s, both at once: in+out %.2f GB/s total (in %.2f, out %.2f if each took the whole time)\n",
                    rep, gin, gout, ((double)IN + OUT) * N / both / 1e9, (double)IN * N / both / 1e9, (double)OUT * N / both / 1e9);
        std::fflush(stdout);
    }
    return 0;
}
