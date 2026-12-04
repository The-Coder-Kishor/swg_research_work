// Unit test of the affine traceback-pointer layouts in tb_mem.h (TB_TBP_BITS == 4):
// every one of the 12 live 4-bit pointers (H source 1..3 x I flag x D flag) at every PE position, plus random
// wavefront words, through Pack -> Write -> Read. Build with -I kernels/global_affine -DTB_SCHEME=1|2
// [-DTB_R3_DECODE_ALL=1]. Also checks the word width against the model (bin 4*PE, r3 8*ceil(PE/5)+2*PE).
#include <cstdio>
#include <cstdlib>
#include "params.h"
#include "tb_mem.h"
static const int LIVE[12] = {1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15};
int main() {
    int bad = 0;
#if TB_SCHEME == 0
    std::printf("scheme 0 has no packing; nothing to test\n");
    return 0;
#else
    const int expect_bits = TB_SCHEME == 1 ? 4 * PE_NUM : 8 * ((PE_NUM + 4) / 5) + 2 * PE_NUM;
    if (TB_WORD_BITS != expect_bits) bad++;
    static tb_mem_t m;
    // exhaustive per position: each PE takes each live value while the others hold varying values
    for (int v = 0; v < 12; v++)
        for (int sh = 0; sh < 12; sh++) {
            tbp_t w[PE_NUM];
            for (int p = 0; p < PE_NUM; p++) w[p] = LIVE[(v + sh * p) % 12];
            const int col = (v * 12 + sh) % TBMEM_SIZE;
            TBMem::Write(m, col, TBMem::Pack(w));
            for (int p = 0; p < PE_NUM; p++)
                if (TBMem::Read(m, p, col) != w[p]) bad++;
        }
    srand(7);
    for (int t = 0; t < 5000; t++) {
        tbp_t w[PE_NUM];
        for (int p = 0; p < PE_NUM; p++) w[p] = LIVE[rand() % 12];
        const int col = rand() % TBMEM_SIZE;
        TBMem::Write(m, col, TBMem::Pack(w));
        for (int p = 0; p < PE_NUM; p++)
            if (TBMem::Read(m, p, col) != w[p]) bad++;
    }
    std::printf("affine codec test (scheme %d, PE %d, word %d bits = %.2f b/cell): %s (%d errors)\n", TB_SCHEME,
                PE_NUM, TB_WORD_BITS, (double)TB_WORD_BITS / PE_NUM, bad ? "FAIL" : "PASS", bad);
    return bad != 0;
#endif
}
