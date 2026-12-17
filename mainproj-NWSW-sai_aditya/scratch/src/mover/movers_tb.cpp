#include <cstdio>
#include <cstring>
#include <vector>
#include <ap_int.h>
#include <hls_stream.h>
#include <ap_axi_sdata.h>
#include "../host/nw_host.h"

static uint64_t nw_rng_state = 88172645463325252ULL;

static inline uint64_t nw_rng(void)
{
    uint64_t x = nw_rng_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    nw_rng_state = x;
    return x;
}

typedef ap_axiu<128, 0, 0, 0> beat128;
typedef ap_axiu<512, 0, 0, 0> beat512;

extern "C" void nw_mm2s(const ap_uint<512> *in, int nbeats, hls::stream<beat128> &out);
extern "C" void nw_s2mm(ap_uint<512> *out, int nbeats, hls::stream<beat512> &in);

static const int COSIM_WORDS = 1024;

static int test_mm2s(int npairs, bool cosim)
{
    nw_hcfg c;
    nw_hcfg_init(&c, 25, 256, 8, 512);
    std::vector<uint8_t> img;
    std::vector<uint8_t> rec((size_t)(1 + c.maxs + c.maxn / 64 + 2) * 16);
    long total = 0;
    for (int k = 0; k < npairs; k++) {
        int m = 1 + (int)(nw_rng() % 200), n = 1 + (int)(nw_rng() % 256);
        std::vector<uint8_t> q(m), r(n);
        for (int i = 0; i < m; i++) q[i] = (uint8_t)(nw_rng() & 3);
        for (int j = 0; j < n; j++) r[j] = (uint8_t)(nw_rng() & 3);
        size_t bytes = nw_hbuild(&c, k, q.data(), m, r.data(), n, rec.data());
        img.insert(img.end(), rec.begin(), rec.begin() + bytes);
        total += (long)(bytes / 16);
    }
    size_t nwords = (size_t)((total + 3) / 4);
    size_t depth = cosim && nwords < (size_t)COSIM_WORDS ? (size_t)COSIM_WORDS : nwords;
    std::vector<ap_uint<512> > mem(depth);
    for (size_t i = 0; i < depth * 64; i++) {
        uint64_t byte = i < img.size() ? img[i] : 0xA5;
        mem[i / 64].range((int)(8 * (i % 64) + 7), (int)(8 * (i % 64))) = byte;
    }
    hls::stream<beat128> st;
    nw_mm2s(mem.data(), (int)total, st);
    long got = 0;
    int bad = 0;
    while (!st.empty()) {
        beat128 t = st.read();
        for (int i = 0; i < 16; i++) {
            uint64_t v = t.data.range(8 * i + 7, 8 * i);
            if (got < total && v != img[(size_t)got * 16 + i]) bad++;
        }
        int want_last = got == total - 1;
        if ((uint64_t)t.last != (uint64_t)want_last) bad++;
        got++;
    }
    int ok = got == total && !bad;
    std::printf("  mm2s pairs=%-4d beats=%-6ld got=%-6ld %s\n", npairs, total, got, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

static int test_s2mm(int nbeats, bool cosim)
{
    size_t depth = cosim ? (size_t)COSIM_WORDS : (size_t)nbeats + 3;
    std::vector<ap_uint<512> > mem(depth);
    std::vector<uint8_t> exp((size_t)nbeats * 64);
    hls::stream<beat512> st;
    for (int b = 0; b < nbeats; b++) {
        beat512 t;
        for (int i = 0; i < 64; i++) {
            uint8_t v = (uint8_t)(nw_rng() & 0xFF);
            exp[(size_t)b * 64 + i] = v;
            uint64_t vv = v;
            t.data.range(8 * i + 7, 8 * i) = vv;
        }
        t.keep = -1;
        t.strb = -1;
        t.last = (b % 2) == 1;
        st.write(t);
    }
    nw_s2mm(mem.data(), nbeats, st);
    int bad = 0;
    for (size_t i = 0; i < depth * 64; i++) {
        uint64_t v = mem[i / 64].range((int)(8 * (i % 64) + 7), (int)(8 * (i % 64)));
        uint64_t want = i < exp.size() ? exp[i] : 0;
        if (v != want) bad++;
    }
    int ok = !bad && st.empty();
    std::printf("  s2mm beats=%-6d mismatched bytes=%d %s\n", nbeats, bad, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    bool full = argc > 1 && std::strcmp(argv[1], "full") == 0;
    int fails = 0;
    if (full) {
        std::printf("=== movers_tb (full) ===\n");
        for (int np = 1; np <= 8; np++) fails += test_mm2s(np, false);
        fails += test_mm2s(50, false);
        fails += test_mm2s(500, false);
        for (int nb : {1, 2, 3, 4, 5, 64, 65, 1000, 4096}) fails += test_s2mm(nb, false);
    } else {
        std::printf("=== movers_tb (tiny, cosim-sized buffers) ===\n");
        for (int np : {1, 2, 3}) fails += test_mm2s(np, true);
        for (int nb : {1, 7, 40}) fails += test_s2mm(nb, true);
    }
    std::printf("=== %s ===\n", fails ? "FAIL" : "ALL PASS");
    return fails ? 1 : 0;
}
