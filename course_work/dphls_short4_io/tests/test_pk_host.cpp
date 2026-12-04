// dphls_short4_io/tests/test_pk_host.cpp: the host's fast pack / unpack (host/host_gl_io_evloop.cpp, copied here
// verbatim in spirit) against pk_fmt.h on random data. g++ -O2 -mbmi2 -I../include test_pk_host.cpp && ./a.out
#include "pk_fmt.h"
#include <immintrin.h>
#include <cstdio>
#include <random>
#include <string>
#include <vector>
int main() {
    const int NB = 8, L = 256, TBL = 2 * L;
    std::mt19937 rng(7);
    auto codes8 = [](const char *c) { uint64_t v; std::memcpy(&v, c, 8); return ((v >> 1) & 0x0303030303030303ULL) ^ ((v >> 2) & 0x0101010101010101ULL); };
    long bad = 0;
    for (int it = 0; it < 20000; it++) {  // pack
        const int n = rng() % (L + 1);
        std::string s; for (int i = 0; i < n; i++) s += "ACGT"[rng() & 3];
        std::vector<uint8_t> x(L / 4, 0xCC), y(L / 4, 0x33);
        int k = 0; char tail[8];
        for (; k + 8 <= n; k += 8) { uint16_t v = (uint16_t)_pext_u64(codes8(s.data() + k), 0x0303030303030303ULL); std::memcpy(&x[k / 4], &v, 2); }
        if (k < n) { std::memset(tail, 'A', 8); std::memcpy(tail, s.data() + k, n - k); uint16_t v = (uint16_t)_pext_u64(codes8(tail), 0x0303030303030303ULL); std::memcpy(&x[k / 4], &v, 2); k += 8; }
        if (k < L) std::memset(&x[k / 4], 0, (L - k) / 4);
        pkf::pack_seq(y.data(), 0, L, s.data(), n);
        if (x != y) bad++;
    }
    uint32_t u4[256]; uint8_t z4[256];
    for (int v = 0; v < 256; v++) { uint32_t w = 0; int z = 4; for (int k = 0; k < 4; k++) { int c = (v >> (2 * k)) & 3; w |= (uint32_t)c << (8 * k); if (c == 0 && z == 4) z = k; } u4[v] = w; z4[v] = z; }
    for (int it = 0; it < 2000; it++) {  // unpack: random batch, paths of random length (codes 1..3, 0 after)
        std::vector<uint8_t> buf(pkf::out_batch_bytes(NB, TBL), 0);
        std::vector<int> len(NB);
        for (int j = 0; j < NB; j++) {
            len[j] = rng() % TBL;  // <= TBL-1 codes
            for (int k = 0; k < len[j]; k++) { int c = 1 + rng() % 3; buf[8 * ((k / 32) * NB + j) + (k % 32) / 4] |= c << (2 * (k % 4)); }
        }
        for (int j = 0; j < NB; j++) {
            std::vector<uint8_t> a(TBL + 8, 9), b(TBL + 8, 9);
            int na = 0;
            { int k = 0; bool done = false;
              for (int w = 0; w < TBL / 32 && !done; w++) { const uint8_t *src = &buf[8 * ((size_t)w * NB + j)];
                for (int y = 0; y < 8; y++, k += 4) { uint8_t v = src[y]; std::memcpy(&a[k], &u4[v], 4); if (z4[v] < 4) { na = k + z4[v] + 1; done = true; break; } } }
              if (!done) na = k; }
            int nb = pkf::unpack_path(buf.data(), NB, TBL, j, b.data());
            if (na != nb || na != len[j] + 1 || std::memcmp(a.data(), b.data(), nb)) bad++;
        }
    }
    std::printf("test_pk_host: %s (bad %ld)\n", bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
