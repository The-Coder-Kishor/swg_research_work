// Exhaustive unit test of the radix-3 encoder/decoder in tb_mem.h (all 3^5 inputs, every digit
// position) and of Pack/Read for every PE index (incl. the padded last group when PE_NUM % 5 != 0).
#include <cstdio>
#include "params.h"
#include "tb_mem.h"
int main() {
    int bad = 0;
    for (int c = 0; c < 243; c++) {
        int d[5], x = c;
        for (int k = 0; k < 5; k++) { d[k] = x % 3; x /= 3; }
        ap_uint<8> b = TBMem::R3Encode5(d[0], d[1], d[2], d[3], d[4]);
        if (b != c) bad++;
        for (int k = 0; k < 5; k++) if (TBMem::R3Decode(b, k) != d[k] + 1) bad++;
    }
#if TB_SCHEME != 0
    static tb_mem_t m;
    for (int t = 0; t < 2000; t++) {
        tbp_t v[PE_NUM];
        for (int p = 0; p < PE_NUM; p++) v[p] = 1 + (p * 7 + t * 13 + (t >> 3)) % 3;
        m[t % TBMEM_SIZE] = TBMem::Pack(v);
        for (int p = 0; p < PE_NUM; p++) if (TBMem::Read(m, p, t % TBMEM_SIZE) != v[p]) bad++;
    }
#endif
    std::printf("r3 codec test (scheme %d, PE %d, word %d bits): %s (%d errors)\n", TB_SCHEME, PE_NUM,
#if TB_SCHEME != 0
                TB_WORD_BITS,
#else
                0,
#endif
                bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
