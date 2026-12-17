#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "xrt/xrt_bo.h"
#include "xrt/xrt_device.h"
#include "xrt/xrt_kernel.h"

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s nw.xclbin in.bin out.bin [iterations]   (in.bin.meta from nw_host_tool genbin)\n", argv[0]);
        return 2;
    }
    int iters = argc > 4 ? std::atoi(argv[4]) : 1;
    if (iters < 1) iters = 1;
    std::ifstream fi(argv[2], std::ios::binary);
    if (!fi) { std::fprintf(stderr, "cannot open %s\n", argv[2]); return 1; }
    std::vector<char> in((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    long nbeats = 0, resbeats = 0, npairs = 0;
    double cells = 0;
    std::string meta = std::string(argv[2]) + ".meta";
    FILE *m = std::fopen(meta.c_str(), "r");
    if (!m || std::fscanf(m, "%ld %ld %ld %lf", &nbeats, &resbeats, &npairs, &cells) != 4) {
        std::fprintf(stderr, "cannot read %s\n", meta.c_str());
        return 1;
    }
    std::fclose(m);
    size_t outbytes = (size_t)resbeats * 64;

    bool emu = std::getenv("XCL_EMULATION_MODE") != nullptr;
    const char *bdf_env = std::getenv("NW_BDF");
    auto device = (!emu && bdf_env) ? xrt::device(std::string(bdf_env)) : xrt::device(0);
    auto uuid = device.load_xclbin(argv[1]);
    auto mm2s = xrt::kernel(device, uuid, "nw_mm2s");
    auto s2mm = xrt::kernel(device, uuid, "nw_s2mm");
    auto bo_in = xrt::bo(device, in.size(), mm2s.group_id(0));
    auto bo_out = xrt::bo(device, outbytes, s2mm.group_id(0));
    std::memcpy(bo_in.map<char *>(), in.data(), in.size());
    std::memset(bo_out.map<char *>(), 0, outbytes);
    bo_in.sync(XCL_BO_SYNC_BO_TO_DEVICE);
    bo_out.sync(XCL_BO_SYNC_BO_TO_DEVICE);

    double kbest = 1e30, ktotal = 0, ebest = 1e30, etotal = 0;
    for (int it = 0; it < iters; it++) {
        auto e0 = std::chrono::steady_clock::now();
        bo_in.sync(XCL_BO_SYNC_BO_TO_DEVICE);
        auto k0 = std::chrono::steady_clock::now();
        auto r_out = s2mm(bo_out, (unsigned)resbeats, nullptr);
        auto r_in = mm2s(bo_in, (unsigned)nbeats, nullptr);
        r_in.wait();
        r_out.wait();
        auto k1 = std::chrono::steady_clock::now();
        bo_out.sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        auto e1 = std::chrono::steady_clock::now();
        double ks = std::chrono::duration<double>(k1 - k0).count();
        double es = std::chrono::duration<double>(e1 - e0).count();
        ktotal += ks;
        etotal += es;
        if (ks < kbest) kbest = ks;
        if (es < ebest) ebest = es;
    }

    std::ofstream fo(argv[3], std::ios::binary);
    fo.write(bo_out.map<char *>(), (std::streamsize)outbytes);
    fo.close();
    std::printf("host: %ld pairs, %.0f cells, %ld input beats, %ld result beats, %d iterations\n",
                npairs, cells, nbeats, resbeats, iters);
    std::printf("host: kernel only (both movers, device buffers already resident): best %.6f s, mean %.6f s, %.2f GCUPS best, %.2f GCUPS mean%s\n",
                kbest, ktotal / iters, cells / kbest / 1e9, cells * iters / ktotal / 1e9,
                emu ? "  [emulation: not a speed figure]" : "");
    std::printf("host: end to end (host-to-device sync, kernels, device-to-host sync): best %.6f s, mean %.6f s, %.2f GCUPS best, %.2f GCUPS mean%s\n",
                ebest, etotal / iters, cells / ebest / 1e9, cells * iters / etotal / 1e9,
                emu ? "  [emulation: not a speed figure]" : "");

    return 0;
}
