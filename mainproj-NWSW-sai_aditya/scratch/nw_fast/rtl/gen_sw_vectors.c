#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../nw_core.h"

#define MM 100
#define NN 128

static int H[MM + 1][NN + 1], E[MM + 1][NN + 1], F[MM + 1][NN + 1];

static int imax(int a, int b) { return a > b ? a : b; }

static int sw_ref(const nw_params *p, const char *q, int m, const char *r, int n)
{
    int best = 0;
    for (int j = 0; j <= n; j++) { H[0][j] = 0; F[0][j] = NW_NEG; E[0][j] = NW_NEG; }
    for (int i = 1; i <= m; i++) {
        H[i][0] = 0; E[i][0] = NW_NEG; F[i][0] = NW_NEG;
        for (int j = 1; j <= n; j++) {
            E[i][j] = imax(H[i][j - 1] - p->open, E[i][j - 1] - p->ext);
            F[i][j] = imax(H[i - 1][j] - p->open, F[i - 1][j] - p->ext);
            int h = H[i - 1][j - 1] + nw_sub(p, q[i - 1], r[j - 1]);
            h = imax(h, imax(E[i][j], F[i][j]));
            H[i][j] = imax(h, 0);
            if (H[i][j] > best) best = H[i][j];
        }
    }
    return best;
}

static int idx(char c) { return c == 'A' ? 0 : c == 'C' ? 1 : c == 'G' ? 2 : 3; }

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s out.txt npairs\n", argv[0]); return 2; }
    int np = atoi(argv[2]);
    nw_params p = {2, 1, 3, 1};
    static char q[MM + 8], r[NN + 8], tmp[NN + 8];
    FILE *f = fopen(argv[1], "wb");
    fprintf(f, "%d\n", np);
    for (int k = 0; k < np; k++) {
        int type = k % 6;
        int m = 1 + (int)(nw_rng() % MM);
        int n = 1 + (int)(nw_rng() % NN);
        if (k % 7 == 0) m = 25;
        if (k % 11 == 0) m = 50;
        if (k % 13 == 0) m = MM;
        if (type == 0) { nw_random_seq(q, m); nw_random_seq(r, n); }
        else if (type == 1 || type == 2) {
            nw_random_seq(q, m);
            n = nw_mutate(q, m, tmp, type == 1 ? 5 : 30, type == 1 ? 2 : 10);
            if (n > NN) n = NN;
            if (n < 1) n = 1;
            memcpy(r, tmp, n);
        }
        else if (type == 3) {
            for (int i = 0; i < m; i++) q[i] = (nw_rng() % 100) < 90 ? 'A' : "ACGT"[nw_rng() & 3];
            for (int j = 0; j < n; j++) r[j] = (nw_rng() % 100) < 90 ? 'A' : "ACGT"[nw_rng() & 3];
        }
        else if (type == 4) {
            for (int i = 0; i < m; i++) q[i] = "ACG"[i % 3];
            for (int j = 0; j < n; j++) r[j] = "ACG"[(j + 1) % 3];
        }
        else { memset(q, 'A', m); memset(r, 'A', n); }
        int best = sw_ref(&p, q, m, r, n);
        fprintf(f, "%d %d\n", m, n);
        for (int i = 0; i < m; i++) fprintf(f, "%d ", idx(q[i]));
        fprintf(f, "\n");
        for (int j = 0; j < n; j++) fprintf(f, "%d ", idx(r[j]));
        fprintf(f, "\n%d\n", best);
        for (int i = 1; i <= m; i++) {
            for (int j = 1; j <= n; j++) fprintf(f, "%d ", H[i][j]);
            fprintf(f, "\n");
        }
    }
    fclose(f);
    return 0;
}
