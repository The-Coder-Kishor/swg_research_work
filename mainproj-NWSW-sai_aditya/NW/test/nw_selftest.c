// Self-test of the NW C reference (nw_core.h): score against an independent three-matrix global DP and,
// for tiny sizes, against exhaustive enumeration of every alignment; every path is replayed and re-scored.
#include <stdio.h>
#include "nw_core.h"

static int best_exh;
// prev: 0 none/match, 1 last op was E (gap in query), 2 last op was F
static void exh(const nw_params *p, const char *q, int m, const char *r, int n, int i, int j, int prev, int sc)
{
    if (i == m && j == n) { if (sc > best_exh) best_exh = sc; return; }
    if (i < m && j < n) exh(p, q, m, r, n, i + 1, j + 1, 0, sc + nw_sub(p, q[i], r[j]));
    if (j < n) exh(p, q, m, r, n, i, j + 1, 1, sc - (prev == 1 ? p->ext : p->open));
    if (i < m) exh(p, q, m, r, n, i + 1, j, 2, sc - (prev == 2 ? p->ext : p->open));
}

static int nw_plain(const nw_params *p, const char *q, int m, const char *r, int n)
{
    int w = n + 1, NEG = -100000000;
    int *H = malloc(sizeof(int) * (m + 1) * w), *E = malloc(sizeof(int) * (m + 1) * w), *F = malloc(sizeof(int) * (m + 1) * w);
    for (int i = 0; i <= m; i++) for (int j = 0; j <= n; j++) { H[i*w+j] = E[i*w+j] = F[i*w+j] = NEG; }
    H[0] = 0;
    for (int j = 1; j <= n; j++) { E[j] = H[j] = -(p->open + (j - 1) * p->ext); }
    for (int i = 1; i <= m; i++) { F[i*w] = H[i*w] = -(p->open + (i - 1) * p->ext); }
    for (int i = 1; i <= m; i++)
        for (int j = 1; j <= n; j++) {
            int e1 = H[i*w+j-1] - p->open, e2 = E[i*w+j-1] - p->ext; E[i*w+j] = e1 > e2 ? e1 : e2;
            int f1 = H[(i-1)*w+j] - p->open, f2 = F[(i-1)*w+j] - p->ext; F[i*w+j] = f1 > f2 ? f1 : f2;
            int h = H[(i-1)*w+j-1] + nw_sub(p, q[i-1], r[j-1]);
            if (E[i*w+j] > h) h = E[i*w+j];
            if (F[i*w+j] > h) h = F[i*w+j];
            H[i*w+j] = h;
        }
    int s = H[m*w+n]; free(H); free(E); free(F); return s;
}

int main(void)
{
    nw_params p = {2, 1, 3, 1};
    long c1 = 0, ex_bad = 0, pl_bad = 0, path_bad = 0;
    for (int it = 0; it < 4000; it++) {
        int m = 1 + (int)(nw_rng() % 6), n = 1 + (int)(nw_rng() % 6);
        char q[16], r[16]; nw_random_seq(q, m); nw_random_seq(r, n);
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1)); char *ops = malloc(m + n + 2); int len = 0;
        int s = nw_align(&p, q, m, r, n, tb, ops, &len, NULL, NULL);
        best_exh = -100000000; exh(&p, q, m, r, n, 0, 0, 0, 0);
        if (s != best_exh) ex_bad++;
        if (s != nw_plain(&p, q, m, r, n)) pl_bad++;
        if (nw_rescore(&p, q, m, r, n, ops, len) != s) path_bad++;
        c1++; free(tb); free(ops);
    }
    printf("tiny: %ld pairs, mismatches vs exhaustive %ld, vs plain DP %ld, bad paths %ld\n", c1, ex_bad, pl_bad, path_bad);
    long c2 = 0, pb = 0, pa = 0;
    for (int it = 0; it < 3000; it++) {
        int m = 1 + (int)(nw_rng() % 200), n = 1 + (int)(nw_rng() % 256);
        char q[256], r[512]; nw_random_seq(q, m);
        int mode = it % 3;
        if (mode == 0) nw_random_seq(r, n);
        else { n = nw_mutate(q, m, r, mode == 1 ? 10 : 40, mode == 1 ? 6 : 25); if (n < 1) { r[0] = 'A'; n = 1; } if (n > 256) continue; }
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1)); char *ops = malloc(m + n + 2); int len = 0;
        int s = nw_align(&p, q, m, r, n, tb, ops, &len, NULL, NULL);
        if (s != nw_plain(&p, q, m, r, n)) pb++;
        if (nw_rescore(&p, q, m, r, n, ops, len) != s) pa++;
        c2++; free(tb); free(ops);
    }
    printf("long: %ld pairs, mismatches vs plain DP %ld, bad paths %ld\n", c2, pb, pa);
    return 0;
}
