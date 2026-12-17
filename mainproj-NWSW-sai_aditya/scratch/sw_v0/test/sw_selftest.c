#include <stdio.h>
#include "../sw_core.h"

static int sw_via_nw(const nw_params *p, const char *q, int m, const char *r, int n)
{
    int best = 0;
    for (int i0 = 0; i0 < m; i0++)
        for (int i1 = i0 + 1; i1 <= m; i1++)
            for (int j0 = 0; j0 < n; j0++)
                for (int j1 = j0 + 1; j1 <= n; j1++) {
                    int s = nw_align(p, q + i0, i1 - i0, r + j0, j1 - j0, NULL, NULL, NULL, NULL, NULL);
                    if (s > best) best = s;
                }
    return best;
}

static int sw_plain(const nw_params *p, const char *q, int m, const char *r, int n)
{
    int w = n + 1;
    int *H = calloc((size_t)(m + 1) * w, sizeof(int));
    int *E = malloc(sizeof(int) * (m + 1) * w);
    int *F = malloc(sizeof(int) * (m + 1) * w);
    for (int k = 0; k < (m + 1) * w; k++) E[k] = F[k] = -1000000;
    int best = 0;
    for (int i = 1; i <= m; i++)
        for (int j = 1; j <= n; j++) {
            int a = H[(i - 1) * w + j - 1] + (q[i - 1] == r[j - 1] ? p->match : -p->mismatch);
            int e1 = H[i * w + j - 1] - p->open, e2 = E[i * w + j - 1] - p->ext;
            E[i * w + j] = e1 > e2 ? e1 : e2;
            int f1 = H[(i - 1) * w + j] - p->open, f2 = F[(i - 1) * w + j] - p->ext;
            F[i * w + j] = f1 > f2 ? f1 : f2;
            int h = 0;
            if (a > h) h = a;
            if (E[i * w + j] > h) h = E[i * w + j];
            if (F[i * w + j] > h) h = F[i * w + j];
            H[i * w + j] = h;
            if (h > best) best = h;
        }
    free(H); free(E); free(F);
    return best;
}

int main(void)
{
    nw_params p = {2, 1, 3, 1};
    long cases = 0, brute_bad = 0, plain_bad = 0, path_bad = 0, empty = 0;
    for (int it = 0; it < 4000; it++) {
        int m = 1 + (int)(nw_rng() % 7), n = 1 + (int)(nw_rng() % 7);
        char q[16], r[16];
        nw_random_seq(q, m);
        nw_random_seq(r, n);
        int len = 0, bi, bj;
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
        char *ops = malloc(m + n + 2);
        int s = sw_align(&p, q, m, r, n, tb, ops, &len, &bi, &bj);
        if (s != sw_via_nw(&p, q, m, r, n)) brute_bad++;
        if (s != sw_plain(&p, q, m, r, n)) plain_bad++;
        if (s == 0) { empty++; if (len != 0 || bi != 0 || bj != 0) path_bad++; }
        else if (sw_rescore(&p, q, m, r, n, bi, bj, ops, len) != s) path_bad++;
        cases++;
        free(tb); free(ops);
    }
    printf("tiny: %ld pairs, mismatches vs substring-NW brute force %ld, vs plain SW %ld, bad paths %ld, empty results %ld\n",
           cases, brute_bad, plain_bad, path_bad, empty);
    long c2 = 0, pb = 0, pa = 0;
    for (int it = 0; it < 3000; it++) {
        int m = 1 + (int)(nw_rng() % 200), n = 1 + (int)(nw_rng() % 256);
        char q[256], r[512];
        nw_random_seq(q, m);
        int mode = it % 3;
        if (mode == 0) nw_random_seq(r, n);
        else { n = nw_mutate(q, m, r, mode == 1 ? 10 : 40, mode == 1 ? 6 : 25); if (n < 1) { r[0] = 'A'; n = 1; } if (n > 256) continue; }
        int len = 0, bi, bj;
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
        char *ops = malloc(m + n + 2);
        int s = sw_align(&p, q, m, r, n, tb, ops, &len, &bi, &bj);
        if (s != sw_plain(&p, q, m, r, n)) pb++;
        if (s > 0 && sw_rescore(&p, q, m, r, n, bi, bj, ops, len) != s) pa++;
        c2++;
        free(tb); free(ops);
    }
    printf("long: %ld pairs, mismatches vs plain SW %ld, bad paths %ld\n", c2, pb, pa);
    return 0;
}
