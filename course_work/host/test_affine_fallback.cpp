// Offline test of host/affine_fallback.h (no FPGA, no XRT): recompute every pair with the CPU fallback and write
// kernel-format lines "<id> 0 <tb_i> <tb_j> <full> <stream>", to be checked by tools/affine_ref.py check (exact +
// optimal-path) or diffed against a kernel/C-sim output. Driver: notes/lp_affine/test_fallback.sh.
// Usage: test_affine_fallback <pairs> <out> <maxlen> <match> <mismatch> <open> <extend> [int_bits=16] [threads=8]
#include "affine_fallback.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <thread>

static uint8_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }  // as host_kern.cpp

int main(int argc, char **argv) {
    if (argc < 8) { std::cerr << "usage: pairs out maxlen match mismatch open extend [int_bits] [threads]\n"; return 2; }
    const int L = std::atoi(argv[3]);
    AffinePen p;
    p.match = std::atoi(argv[4]); p.mismatch = std::atoi(argv[5]); p.open = std::atoi(argv[6]); p.extend = std::atoi(argv[7]);
    p.ib = argc > 8 ? std::atoi(argv[8]) : 16;
    p.ninf = p.ib >= 16 ? -30000 : -1024;
    const int T = argc > 9 ? std::atoi(argv[9]) : 8;
    std::vector<std::pair<std::string, std::string>> pairs;
    {
        std::ifstream f(argv[1]);
        std::string q, r;
        while (f >> q >> r) pairs.emplace_back(q, r);
    }
    const size_t tbl = 2 * (size_t)L;
    std::vector<std::string> lines(pairs.size());
    std::vector<double> ms(pairs.size());
    std::atomic<size_t> next{0};
    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::thread> th;
    for (int t = 0; t < T; t++)
        th.emplace_back([&]() {
            std::vector<uint8_t> P;
            for (size_t k; (k = next++) < pairs.size();) {
                auto a = std::chrono::steady_clock::now();
                std::vector<uint8_t> q(pairs[k].first.size()), r(pairs[k].second.size());
                std::transform(pairs[k].first.begin(), pairs[k].first.end(), q.begin(), b2n);
                std::transform(pairs[k].second.begin(), pairs[k].second.end(), r.begin(), b2n);
                lines[k] = std::to_string(k) + " 0 " + affine_fallback_fields(q.data(), q.size(), r.data(), r.size(), p, tbl, P);
                ms[k] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
            }
        });
    for (auto &t : th) t.join();
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::ofstream fo(argv[2]);
    for (auto &l : lines) fo << l << '\n';
    double sum = 0, mx = 0;
    for (double x : ms) { sum += x; mx = std::max(mx, x); }
    std::printf("fallback pairs=%zu threads=%d wall_s=%.3f cpu_ms_mean=%.2f cpu_ms_max=%.2f\n", pairs.size(), T, wall,
                pairs.empty() ? 0.0 : sum / pairs.size(), mx);
    return 0;
}
