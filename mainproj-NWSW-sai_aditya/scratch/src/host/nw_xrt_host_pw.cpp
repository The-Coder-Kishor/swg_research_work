#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>
#include <string>
#include <vector>
#include "xrt/xrt_bo.h"
#include "xrt/xrt_device.h"
#include "xrt/xrt_kernel.h"

struct Smp { double t; int ph; std::string s; };

static double field(const std::string &s, const char *key)
{
    size_t p = s.find(key);
    if (p == std::string::npos) return -1;
    p = s.find(':', p);
    if (p == std::string::npos) return -1;
    p++;
    while (p < s.size() && (s[p] == ' ' || s[p] == '"')) p++;
    return std::atof(s.c_str() + p);
}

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
    std::atomic<int> phase(0);
    std::atomic<bool> stopflag(false);
    std::vector<Smp> smp;
    std::mutex mu;
    auto tz = std::chrono::steady_clock::now();
    std::thread sampler([&]() {
        while (!stopflag) {
            std::string r;
            try { r = device.get_info<xrt::info::device::electrical>(); } catch (...) { r = "ERR"; }
            double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - tz).count();
            { std::lock_guard<std::mutex> g(mu); smp.push_back({t, phase.load(), r}); }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    auto mm2s = xrt::kernel(device, uuid, "nw_mm2s");
    auto s2mm = xrt::kernel(device, uuid, "nw_s2mm");
    auto bo_in = xrt::bo(device, in.size(), mm2s.group_id(0));
    auto bo_out = xrt::bo(device, outbytes, s2mm.group_id(0));
    std::memcpy(bo_in.map<char *>(), in.data(), in.size());
    std::memset(bo_out.map<char *>(), 0, outbytes);
    bo_in.sync(XCL_BO_SYNC_BO_TO_DEVICE);
    bo_out.sync(XCL_BO_SYNC_BO_TO_DEVICE);

    phase = 1;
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

    phase = 2;
    std::vector<xrt::bo> bi, bo;
    for (int k = 0; k < 2; k++) {
        bi.emplace_back(device, in.size(), mm2s.group_id(0));
        bo.emplace_back(device, outbytes, s2mm.group_id(0));
    }
    std::vector<char> outh(outbytes);
    auto launch = [&](int k) {
        auto a = s2mm(bo[k], (unsigned)resbeats, nullptr);
        auto b = mm2s(bi[k], (unsigned)nbeats, nullptr);
        return std::make_pair(a, b);
    };
    auto stage = [&](int k) {
        std::memcpy(bi[k].map<char *>(), in.data(), in.size());
        bi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
    };
    auto drain = [&](int k) {
        bo[k].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
        std::memcpy(outh.data(), bo[k].map<char *>(), outbytes);
    };
    std::thread worker;
    auto p0 = std::chrono::steady_clock::now();
    stage(0);
    auto cur = launch(0);
    for (int i = 0; i < iters; i++) {
        int k = i % 2;
        if (i + 1 < iters) stage(1 - k);
        cur.second.wait();
        cur.first.wait();
        if (worker.joinable()) worker.join();
        if (i + 1 < iters) cur = launch(1 - k);
        worker = std::thread(drain, k);
    }
    if (worker.joinable()) worker.join();
    auto p1 = std::chrono::steady_clock::now();
    double ps = std::chrono::duration<double>(p1 - p0).count();
    std::string ovname = std::string(argv[3]) + ".ov";
    std::ofstream fv(ovname, std::ios::binary);
    fv.write(outh.data(), (std::streamsize)outbytes);
    fv.close();
    std::printf("host: overlapped end to end (double-buffered, output copy on a second thread, host copy in and out included, %d batches): total %.6f s, %.6f s per batch, %.2f GCUPS%s\n",
                iters, ps, ps / iters, cells * iters / ps / 1e9,
                emu ? "  [emulation: not a speed figure]" : "");
    phase = 3;
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    stopflag = true;
    sampler.join();
    const char *pname[4] = {"idle (kernels loaded, not running)", "serial kernel loop", "overlapped loop", "after"};
    for (int ph = 0; ph < 4; ph++) {
        int n = 0, nv = 0;
        double sum = 0, mx = 0, tmin = 1e30, tmax = 0;
        std::string last;
        for (auto &x : smp) {
            if (x.ph != ph) continue;
            n++;
            tmin = std::min(tmin, x.t);
            tmax = std::max(tmax, x.t);
            double w = field(x.s, "power_consumption_watts");
            if (w >= 0) { nv++; sum += w; mx = std::max(mx, w); }
            last = x.s;
        }
        std::printf("power: phase %-36s samples %d (%.2f s), power_consumption_watts mean %.2f max %.2f over %d valid\n",
                    pname[ph], n, n ? tmax - tmin : 0.0, nv ? sum / nv : -1.0, mx, nv);
        if (ph == 0 || ph == 2) std::printf("power: last raw sample in phase %d: %s\n", ph, last.c_str());
    }
    std::printf("power: note this run samples the card during the timing loops; use the earlier runs for GCUPS\n");
    return 0;
}
