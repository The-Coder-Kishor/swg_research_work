// C-sim testbench for the E7 traceback-to-HBM kernel: run, decode dumps on the host, emit oracle lines.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "params.h"
#include "dp_hls_common.h"
#include "tb_mem.h"
#include "../../host/tbhbm_decode.h"
typedef ap_uint<512> beat_t;
#define E7_BEATS ((TBMEM_SIZE * TB_WORD_BITS + 511) / 512)
#define A(i) beat_t *tb_hbm##i
extern "C" void seq_align_tbhbm(char_t (&)[MAX_QUERY_LENGTH][N_BLOCKS], char_t (&)[MAX_REFERENCE_LENGTH][N_BLOCKS],
                                idx_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS], const Penalties (&)[N_BLOCKS], idx_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS],
                                A(0)
#if N_BLOCKS >= 2
                                , A(1)
#endif
#if N_BLOCKS >= 4
                                , A(2), A(3)
#endif
);
static char_t b2n(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }
static char_t qb[MAX_QUERY_LENGTH][N_BLOCKS], rb[MAX_REFERENCE_LENGTH][N_BLOCKS];
static beat_t dump[N_BLOCKS][E7_BEATS + 1];
int main(int argc, char **argv) {
    std::ifstream fi(argv[1]); std::ofstream fo(argv[2]);
    std::vector<std::pair<std::string, std::string>> P; std::string q, r;
    while (fi >> q >> r) P.emplace_back(q, r);
    Penalties pen[N_BLOCKS];
    for (int b = 0; b < N_BLOCKS; b++) { pen[b].match = 2; pen[b].mismatch = -3; pen[b].linear_gap = -1; }
    for (size_t base = 0; base < P.size(); base += N_BLOCKS) {
        idx_t ql[N_BLOCKS], rl[N_BLOCKS], ti[N_BLOCKS], tj[N_BLOCKS];
        for (int b = 0; b < N_BLOCKS; b++) {
            auto &p = P[std::min(base + b, P.size() - 1)];
            ql[b] = p.first.size(); rl[b] = p.second.size();
            for (int i = 0; i < MAX_QUERY_LENGTH; i++) qb[i][b] = i < (int)p.first.size() ? b2n(p.first[i]) : char_t(0);
            for (int i = 0; i < MAX_REFERENCE_LENGTH; i++) rb[i][b] = i < (int)p.second.size() ? b2n(p.second[i]) : char_t(0);
        }
        seq_align_tbhbm(qb, rb, ql, rl, pen, ti, tj, dump[0]
#if N_BLOCKS >= 2
            , dump[1]
#endif
#if N_BLOCKS >= 4
            , dump[2], dump[3]
#endif
        );
        for (int b = 0; b < N_BLOCKS && base + b < P.size(); b++) {
            std::vector<uint8_t> bytes((E7_BEATS + 1) * 64);
            for (int k = 0; k <= E7_BEATS; k++) for (int x = 0; x < 64; x++) bytes[k * 64 + x] = dump[b][k].range(8 * x + 7, 8 * x);
            fo << (base + b) << " 0 " << ti[b] << ' ' << tj[b] << " 0 " << tbhbm::traceback(bytes.data(), ql[b], rl[b], PE_NUM, TB_SCHEME) << '\n';
        }
    }
    return 0;
}
