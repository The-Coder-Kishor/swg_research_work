#include <cstdio>
#include <cstdlib>
#include <vector>
#include "nw_dchain2.h"

extern "C" {
int nw_ref_align(const char *q, int m, const char *r, int n, unsigned char *tb);
void nw_ref_random(char *s, int len);
int nw_ref_mutate(const char *src, int len, char *dst);
unsigned long long nw_ref_rng(void);
}

static ch_t code(char c)
{
    return c == 'A' ? 0 : c == 'C' ? 1 : c == 'G' ? 2 : 3;
}

static tb_t tbmem[NW_P][NW_MAXN];

int main()
{
    long cases = 0, score_bad = 0, bit_bad = 0;
    for (int it = 0; it < 600; it++) {
        int S = 1 + (int)(nw_ref_rng() % 3);
        int m = (S - 1) * NW_P + 1 + (int)(nw_ref_rng() % NW_P);
        std::vector<char> q(m), r(2 * m + 64);
        nw_ref_random(q.data(), m);
        int n;
        if (it % 3 == 1) {
            n = nw_ref_mutate(q.data(), m, r.data());
        } else {
            n = 1 + (int)(nw_ref_rng() % 60);
            nw_ref_random(r.data(), n);
        }
        if (n < 1) { r[0] = 'A'; n = 1; }
        if (S * n > NW_MAXN) continue;

        std::vector<unsigned char> reftb((size_t)(m + 1) * (n + 1));
        int want = nw_ref_align(q.data(), m, r.data(), n, reftb.data());

        std::vector<int> prevV(n), prevP(n);
        for (int s = 0; s < S; s++) {
            int rows = m - s * NW_P < NW_P ? m - s * NW_P : NW_P;
            ch_t qry[NW_P];
            for (int k = 0; k < NW_P; k++) qry[k] = k < rows ? code(q[s * NW_P + k]) : (ch_t)0;
            hls::stream<ch_t> rin;
            hls::stream<uv_t> bv, ov;
            hls::stream<g_t> bp, op;
            for (int j = 0; j < n; j++) {
                rin.write(code(r[j]));
                bv.write(s == 0 ? (j == 0 ? -3 : -1) : prevV[j]);
                bp.write(s == 0 ? 0 : prevP[j]);
            }
            nw_dchain2(qry, n, rows, s == 0, s * n, rin, bv, bp, ov, op, tbmem);
            for (int j = 0; j < n; j++) {
                prevV[j] = (int)ov.read();
                prevP[j] = (int)op.read();
            }
        }
        int got = -(3 + (m - 1));
        for (int j = 0; j < n; j++) got += prevV[j];
        cases++;
        if (got != want) score_bad++;
        for (int s = 0; s < S; s++)
            for (int k = 0; k < NW_P; k++) {
                int row = s * NW_P + k + 1;
                if (row > m) continue;
                for (int j = 0; j < n; j++) {
                    int g = (int)tbmem[k][s * n + j];
                    int ref = reftb[(size_t)row * (n + 1) + j + 1];
                    if (g != ref) bit_bad++;
                }
            }
    }
    std::printf("nw_dchain P=%d: %ld pairs, score mismatches %ld, direction-bit mismatches %ld\n", NW_P,
                cases, score_bad, bit_bad);
    return (score_bad || bit_bad || cases == 0) ? 1 : 0;
}
