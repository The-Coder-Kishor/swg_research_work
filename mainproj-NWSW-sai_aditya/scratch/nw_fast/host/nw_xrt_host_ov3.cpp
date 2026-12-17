#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>
#include <utility>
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

    // Queue-ahead loop: the next kernel pair is submitted before the current
    // one finishes, so the card does not idle while the host wakes up. Three
    // buffer sets keep a kernel's output from being overwritten while it is
    // still being copied out.
    {
        const int NB = 3;
        std::vector<xrt::bo> qi, qo;
        for (int k = 0; k < NB; k++) {
            qi.emplace_back(device, in.size(), mm2s.group_id(0));
            qo.emplace_back(device, outbytes, s2mm.group_id(0));
        }
        std::vector<char> outq(outbytes);
        std::vector<xrt::run> ra(iters), rb(iters);
        auto stageq = [&](int k) {
            std::memcpy(qi[k].map<char *>(), in.data(), in.size());
            qi[k].sync(XCL_BO_SYNC_BO_TO_DEVICE);
        };
        auto launchq = [&](int i) {
            int k = i % NB;
            ra[i] = s2mm(qo[k], (unsigned)resbeats, nullptr);
            rb[i] = mm2s(qi[k], (unsigned)nbeats, nullptr);
        };
        auto drainq = [&](int k) {
            qo[k].sync(XCL_BO_SYNC_BO_FROM_DEVICE);
            std::memcpy(outq.data(), qo[k].map<char *>(), outbytes);
        };
        auto waitq = [&](xrt::run &r, int i) {
            if (r.wait(std::chrono::milliseconds(30000)) == ERT_CMD_STATE_TIMEOUT) {
                std::fprintf(stderr, "host: queued batch %d timed out\n", i);
                std::exit(3);
            }
        };
        std::thread wq;
        auto q0 = std::chrono::steady_clock::now();
        stageq(0);
        launchq(0);
        if (iters > 1) { stageq(1); launchq(1); }
        for (int i = 0; i < iters; i++) {
            waitq(rb[i], i);
            waitq(ra[i], i);
            if (wq.joinable()) wq.join();
            wq = std::thread(drainq, i % NB);
            if (i + 2 < iters) { stageq((i + 2) % NB); launchq(i + 2); }
        }
        if (wq.joinable()) wq.join();
        auto q1 = std::chrono::steady_clock::now();
        double qs = std::chrono::duration<double>(q1 - q0).count();
        std::string qname = std::string(argv[3]) + ".q";
        std::ofstream fq(qname, std::ios::binary);
        fq.write(outq.data(), (std::streamsize)outbytes);
        fq.close();
        std::printf("host: queued overlapped end to end (next kernel submitted before the current one ends, %d batches): total %.6f s, %.6f s per batch, %.2f GCUPS%s\n",
                    iters, qs, qs / iters, cells * iters / qs / 1e9,
                    emu ? "  [emulation: not a speed figure]" : "");
    }
    return 0;
}
