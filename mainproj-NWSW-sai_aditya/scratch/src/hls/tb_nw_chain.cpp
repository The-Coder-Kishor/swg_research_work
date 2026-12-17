#include <cstdio>
#include <cstdlib>
#include <vector>
#include "nw_chain.h"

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
    for (int it = 0; it < 400; it++) {
        int S = 1 + (int)(nw_ref_rng() % 3);
        int m = S * NW_P;
        std::vector<char> q(m), r(2 * m + 64);
        nw_ref_random(q.data(), m);
        int n;
        if (it & 1) {
            n = nw_ref_mutate(q.data(), m, r.data());
        } else {
            n = 1 + (int)(nw_ref_rng() % 60);
            nw_ref_random(r.data(), n);
        }
        if (n < 1) { r[0] = 'A'; n = 1; }
        if (S * n > NW_MAXN) continue;

        std::vector<unsigned char> reftb((size_t)(m + 1) * (n + 1));
        int want = nw_ref_align(q.data(), m, r.data(), n, reftb.data());

        std::vector<int> prevH(n), prevF(n);
        for (int s = 0; s < S; s++) {
            ch_t qry[NW_P];
            for (int k = 0; k < NW_P; k++) qry[k] = code(q[s * NW_P + k]);
            hls::stream<ch_t> rin;
            hls::stream<sc_t> bh, bf, oh, of;
            for (int j = 0; j < n; j++) {
                rin.write(code(r[j]));
                bh.write(s == 0 ? -(3 + j) : prevH[j]);
                bf.write(s == 0 ? NW_NEG : prevF[j]);
            }
            nw_chain(qry, n, s * NW_P, s * n, rin, bh, bf, oh, of, tbmem);
            for (int j = 0; j < n; j++) {
                prevH[j] = (int)oh.read();
                prevF[j] = (int)of.read();
            }
        }
        cases++;
        if (prevH[n - 1] != want) score_bad++;
        for (int s = 0; s < S; s++)
            for (int k = 0; k < NW_P; k++)
                for (int j = 0; j < n; j++) {
                    int got = (int)tbmem[k][s * n + j];
                    int ref = reftb[(size_t)(s * NW_P + k + 1) * (n + 1) + j + 1];
                    if (got != ref) bit_bad++;
                }
    }
    std::printf("nw_chain P=%d W=%d: %ld pairs, score mismatches %ld, direction-bit mismatches %ld\n", NW_P, NW_W, cases,
                score_bad, bit_bad);
    return (score_bad || bit_bad || cases == 0) ? 1 : 0;
}
