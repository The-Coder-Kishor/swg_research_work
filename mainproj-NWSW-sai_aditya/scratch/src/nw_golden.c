#include <stdio.h>
#include <time.h>
#include "nw_core.h"

static int brute(const nw_params *p, const char *q, int m, const char *r, int n, int i, int j, int prev)
{
    if (i == m && j == n) return 0;
    int best = NW_NEG;
    if (i < m && j < n) {
        int v = nw_sub(p, q[i], r[j]) + brute(p, q, m, r, n, i + 1, j + 1, 0);
        if (v > best) best = v;
    }
    if (j < n) {
        int v = -(prev == 1 ? p->ext : p->open) + brute(p, q, m, r, n, i, j + 1, 1);
        if (v > best) best = v;
    }
    if (i < m) {
        int v = -(prev == 2 ? p->ext : p->open) + brute(p, q, m, r, n, i + 1, j, 2);
        if (v > best) best = v;
    }
    return best;
}

static double now(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(void)
{
    nw_params sets[4] = {{2, 1, 3, 1}, {2, 1, 2, 2}, {1, 1, 4, 1}, {5, 4, 6, 2}};
    long brute_cases = 0, brute_bad = 0;
    for (int s = 0; s < 4; s++) {
        for (int it = 0; it < 4000; it++) {
            int m = 1 + (int)(nw_rng() % 6), n = 1 + (int)(nw_rng() % 6);
            char q[8], r[8];
            nw_random_seq(q, m);
            nw_random_seq(r, n);
            int want = brute(&sets[s], q, m, r, n, 0, 0, 0);
            int got = nw_align(&sets[s], q, m, r, n, NULL, NULL, NULL, NULL, NULL);
            brute_cases++;
            if (want != got) {
                if (brute_bad < 5) printf("BRUTE MISMATCH set %d m=%d n=%d want %d got %d\n", s, m, n, want, got);
                brute_bad++;
            }
        }
    }
    printf("brute-force optimum: %ld cases, %ld mismatches\n", brute_cases, brute_bad);

    long tb_cases = 0, tb_bad = 0, so_bad = 0;
    for (int s = 0; s < 4; s++) {
        for (int it = 0; it < 3000; it++) {
            int m = 1 + (int)(nw_rng() % 80), n;
            char q[200], r[200];
            nw_random_seq(q, m);
            if (it & 1) n = nw_mutate(q, m, r, 10, 6);
            else { n = 1 + (int)(nw_rng() % 80); nw_random_seq(r, n); }
            if (n < 1) { r[0] = 'A'; n = 1; }
            uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
            char *ops = malloc((size_t)(m + n + 2));
            int len = 0;
            int sc = nw_align(&sets[s], q, m, r, n, tb, ops, &len, NULL, NULL);
            int so = nw_align(&sets[s], q, m, r, n, NULL, NULL, NULL, NULL, NULL);
            int re = nw_rescore(&sets[s], q, m, r, n, ops, len);
            tb_cases++;
            if (sc != re) {
                if (tb_bad < 5) printf("TRACEBACK MISMATCH set %d m=%d n=%d score %d rescored %d\n", s, m, n, sc, re);
                tb_bad++;
            }
            if (sc != so) so_bad++;
            free(tb);
            free(ops);
        }
    }
    printf("traceback rescore: %ld cases, %ld mismatches; score-only vs traceback mismatches: %ld\n", tb_cases, tb_bad, so_bad);

    int dims[3] = {150, 500, 1000};
    for (int d = 0; d < 3; d++) {
        int L = dims[d];
        int pairs = d == 0 ? 20000 : d == 1 ? 2000 : 400;
        char *q = malloc(L), *r = malloc(L + 64);
        nw_random_seq(q, L);
        int n = nw_mutate(q, L, r, 10, 6);
        uint8_t *tb = malloc((size_t)(L + 1) * (n + 1));
        char *ops = malloc((size_t)(L + n + 2));
        int len, sink = 0, lo, hi, wlo = 0, whi = 0;
        double t0 = now();
        for (int k = 0; k < pairs; k++) sink += nw_align(&sets[0], q, L, r, n, NULL, NULL, NULL, NULL, NULL);
        double t1 = now();
        for (int k = 0; k < pairs; k++) sink += nw_align(&sets[0], q, L, r, n, tb, ops, &len, &lo, &hi);
        double t2 = now();
        nw_align(&sets[0], q, L, r, n, NULL, NULL, NULL, &wlo, &whi);
        double cells = (double)L * n * pairs;
        printf("L=%4d (pair %dx%d): score-only %.3f GCUPS, with traceback %.3f GCUPS (one core, scalar, naive; value range %d..%d; sink %d)\n",
               L, L, n, cells / (t1 - t0) / 1e9, cells / (t2 - t1) / 1e9, wlo, whi, sink & 1);
        free(q); free(r); free(tb); free(ops);
    }
    return (brute_bad || tb_bad || so_bad) ? 1 : 0;
}
