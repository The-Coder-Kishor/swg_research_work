#include <stdio.h>
#include "nw_core.h"

static int code(char c)
{
    return c == 'A' ? 0 : c == 'C' ? 1 : c == 'G' ? 2 : 3;
}

static void fill_kind(char *s, int len, int kind, int phase)
{
    static const char a[4] = {'A', 'C', 'G', 'T'};
    for (int i = 0; i < len; i++) {
        int c;
        if (kind == 0) c = 0;
        else if (kind == 1) c = 1;
        else if (kind == 2) c = (i + phase) & 1;
        else if (kind == 3) c = ((i + phase) / 3) & 3;
        else if (kind == 4) c = ((i + phase) / 17) & 3;
        else if (kind == 5) c = (i + phase) & 3;
        else c = (int)(nw_rng() & 3);
        s[i] = a[c];
    }
}

static void emit(FILE *f, const nw_params *p, const char *q, int m, const char *r, int n)
{
    uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
    char *ops = malloc(m + n + 2);
    int len = 0, bi = 0, bj = 0;
    int want = nw_align(p, q, m, r, n, tb, ops, &len, NULL, NULL); bi = m; bj = n;
    fprintf(f, "%d %d\n", m, n);
    for (int i = 0; i < m; i++) fprintf(f, "%d ", code(q[i]));
    fprintf(f, "\n");
    for (int j = 0; j < n; j++) fprintf(f, "%d ", code(r[j]));
    fprintf(f, "\n%d\n%d\n", want, len);
    for (int i = 0; i < len; i++) fprintf(f, "%d ", ops[i] == 'M' ? 0 : ops[i] == 'E' ? 1 : 2);
    fprintf(f, "\n%d %d\n", bi, bj);
    free(tb);
    free(ops);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "nw_vec.txt";
    int npairs = argc > 2 ? atoi(argv[2]) : 200;
    int mlo = argc > 3 ? atoi(argv[3]) : 1;
    int mhi = argc > 4 ? atoi(argv[4]) : 80;
    int mode = argc > 5 ? atoi(argv[5]) : 0;
    int nmax = argc > 6 ? atoi(argv[6]) : 60;
    int fixed_n = argc > 7 ? atoi(argv[7]) : 0;
    nw_params p = {2, 1, 3, 1};
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    if (mode == 5) {
        static const int ms[] = {1, 2, 3, 24, 25, 26, 49, 50, 51, 100, 150, 199, 200};
        static const int ns[] = {1, 2, 3, 24, 25, 26, 27, 50, 100, 150, 200, 201, 255, 256};
        long total = 13L * 14 * 7 * 7 * 4 + 3000;
        fprintf(f, "%ld\n", total);
        long cnt = 0;
        for (int mi = 0; mi < 13; mi++) for (int ni = 0; ni < 14; ni++)
        for (int k1 = 0; k1 < 7; k1++) for (int k2 = 0; k2 < 7; k2++) for (int ph = 0; ph < 4; ph++) {
            char q[300], r[300];
            fill_kind(q, ms[mi], k1, 0);
            fill_kind(r, ns[ni], k2, ph);
            emit(f, &p, q, ms[mi], r, ns[ni]);
            cnt++;
        }
        while (cnt < total) {
            int m = 100 + (int)(nw_rng() % 101), n;
            char q[300], r[300], t[300];
            nw_random_seq(q, m);
            int cut = (int)(nw_rng() % 60) + 5, at = (int)(nw_rng() % (m - cut));
            int o = 0;
            for (int i = 0; i < m; i++) { if (i >= at && i < at + cut) continue; t[o++] = q[i]; }
            int ins = (int)(nw_rng() % 40);
            n = 0;
            for (int i = 0; i < o; i++) { r[n++] = t[i]; if (i == o / 2) for (int z = 0; z < ins; z++) r[n++] = "ACGT"[nw_rng() & 3]; }
            if (n < 1 || n > 256) continue;
            emit(f, &p, q, m, r, n);
            cnt++;
        }
        fclose(f);
        return 0;
    }
    fprintf(f, "%d\n", npairs);
    for (int k = 0; k < npairs; k++) {
        int m, n;
        char q[1024], r[2048];
        for (;;) {
            m = mlo + (int)(nw_rng() % (mhi - mlo + 1));
            nw_random_seq(q, m);
            int md = mode == 3 ? 0 : mode == 1 ? 1 : mode == 4 ? 4 : k % 3;
            if (md == 1) n = nw_mutate(q, m, r, 10, 6);
            else if (md == 2) n = nw_mutate(q, m, r, 40, 25);
            else if (md == 4) {
                int cl = m / 3 + (int)(nw_rng() % (m / 2 + 1));
                if (cl > m) cl = m;
                int qs = (int)(nw_rng() % (m - cl + 1));
                char core[1024];
                int cn = nw_mutate(q + qs, cl, core, 8, 4);
                int pre = (int)(nw_rng() % 40), post = (int)(nw_rng() % 40);
                n = 0;
                for (int z = 0; z < pre; z++) r[n++] = "ACGT"[nw_rng() & 3];
                for (int z = 0; z < cn; z++) r[n++] = core[z];
                for (int z = 0; z < post; z++) r[n++] = "ACGT"[nw_rng() & 3];
            } else { n = fixed_n > 0 ? fixed_n : 1 + (int)(nw_rng() % nmax); nw_random_seq(r, n); }
            if (n >= 1 && n <= nmax) break;
        }
        emit(f, &p, q, m, r, n);
    }
    fclose(f);
    return 0;
}
