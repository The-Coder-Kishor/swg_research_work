#include <stdio.h>
#include <math.h>
#include "nw_core.h"

typedef struct {
    int score;
    long violations;
    long tb_bad;
    long last_cycle;
} sim_result;

static sim_result simulate(const nw_params *p, const char *q, int m, const char *r, int n,
                           int P, int G, const uint8_t *ref_tb)
{
    sim_result res = {0, 0, 0, 0};
    int S = (m + P - 1) / P;
    long T = (long)(S - 1) * G + n + P + 2;
    int *hout = calloc(P, sizeof(int)), *fout = calloc(P, sizeof(int));
    int *nh = calloc(P, sizeof(int)), *nf = calloc(P, sizeof(int));
    int *upprev = calloc(P, sizeof(int)), *nup = calloc(P, sizeof(int));
    int *hreg = calloc(P, sizeof(int)), *ereg = calloc(P, sizeof(int));
    int *nhreg = calloc(P, sizeof(int)), *nereg = calloc(P, sizeof(int));
    char *act = calloc(P, 1);
    int *fifoH = calloc(n + 2, sizeof(int)), *fifoF = calloc(n + 2, sizeof(int));
    int *fifoS = malloc((n + 2) * sizeof(int));
    int *wj = malloc(P * sizeof(int)), *ws = malloc(P * sizeof(int));
    for (int j = 0; j < n + 2; j++) fifoS[j] = -1;
    for (long t = 0; t < T; t++) {
        for (int k = 0; k < P; k++) {
            act[k] = 0;
            if (t < k) continue;
            long off = t - k;
            int s = (int)(off / G), rem = (int)(off % G);
            if (rem >= n) continue;
            int i = s * P + k + 1, j = rem + 1;
            if (i > m) continue;
            act[k] = 1;
            res.last_cycle = t;
            int uh, uf;
            if (k > 0) {
                uh = hout[k - 1];
                uf = fout[k - 1];
            } else if (s == 0) {
                uh = -(p->open + (j - 1) * p->ext);
                uf = NW_NEG;
            } else {
                if (fifoS[j] != s - 1) res.violations++;
                uh = fifoH[j];
                uf = fifoF[j];
            }
            int hl, e, dg;
            if (j == 1) {
                hl = -(p->open + (i - 1) * p->ext);
                e = NW_NEG;
                dg = (i - 1 == 0) ? 0 : -(p->open + (i - 2) * p->ext);
            } else {
                hl = hreg[k];
                e = ereg[k];
                dg = upprev[k];
            }
            int e_open = hl - p->open, e_ext = e - p->ext;
            int e_bit = e_ext > e_open;
            e = e_bit ? e_ext : e_open;
            int f_open = uh - p->open, f_ext = uf - p->ext;
            int f_bit = f_ext > f_open;
            int f = f_bit ? f_ext : f_open;
            int h = dg + nw_sub(p, q[i - 1], r[j - 1]);
            int dir = 0;
            if (e > h) { h = e; dir = 1; }
            if (f > h) { h = f; dir = 2; }
            nh[k] = h;
            nf[k] = f;
            nup[k] = uh;
            nhreg[k] = h;
            nereg[k] = e;
            wj[k] = j;
            ws[k] = s;
            if (ref_tb) {
                uint8_t b = (uint8_t)(dir | (e_bit << 2) | (f_bit << 3));
                if (b != ref_tb[(size_t)i * (n + 1) + j]) res.tb_bad++;
            }
            if (i == m && j == n) res.score = h;
        }
        for (int k = 0; k < P; k++) {
            if (!act[k]) continue;
            hout[k] = nh[k];
            fout[k] = nf[k];
            upprev[k] = nup[k];
            hreg[k] = nhreg[k];
            ereg[k] = nereg[k];
            if (k == P - 1 && ws[k] < S - 1) {
                fifoH[wj[k]] = nh[k];
                fifoF[wj[k]] = nf[k];
                fifoS[wj[k]] = ws[k];
            }
        }
    }
    free(hout); free(fout); free(nh); free(nf); free(upprev); free(nup);
    free(hreg); free(ereg); free(nhreg); free(nereg); free(act);
    free(fifoH); free(fifoF); free(fifoS); free(wj); free(ws);
    return res;
}

static long cycles_per_pair(int m, int n, int P)
{
    int S = (m + P - 1) / P;
    int G = n > P ? n : P;
    return (long)(S - 1) * G + n;
}

static double avg_path(const nw_params *p, int L)
{
    int reps = L <= 500 ? 20 : 4;
    double tot = 0;
    char *q = malloc(L), *r = malloc(L + 128);
    for (int k = 0; k < reps; k++) {
        nw_random_seq(q, L);
        int n = nw_mutate(q, L, r, 10, 6);
        if (n < 1) { r[0] = 'A'; n = 1; }
        uint8_t *tb = malloc((size_t)(L + 1) * (n + 1));
        char *ops = malloc((size_t)(L + n + 2));
        int len = 0;
        nw_align(p, q, L, r, n, tb, ops, &len, NULL, NULL);
        tot += len;
        free(tb); free(ops);
    }
    free(q); free(r);
    return tot / reps;
}

static void sweep(const nw_params *p, int bits, int budget, double mhz)
{
    static const int lens[] = {100, 150, 250, 300, 500, 1000, 2000};
    static const int pcs[] = {16, 25, 32, 40, 50, 64, 75, 80, 100, 125, 128, 150, 160, 200, 250,
                              256, 300, 400, 500, 512, 1000, 1024, 2000, 2048};
    int lut_pe = bits == 2 ? 100 : 250;
    printf("\n== sweep: %d bits per cell (%s), PE budget %d, clock %.0f MHz (model; peak %.1f GCUPS) ==\n",
           bits, bits == 2 ? "linear" : "affine", budget, mhz, budget * mhz * 1e6 / 1e9);
    printf("%5s %5s %6s %5s %6s %7s %-14s %6s %9s %9s %11s\n", "L", "P", "arrays", "S", "util%", "GCUPS",
           "traceback mem", "LUT(K)", "avgpath", "tb/step=1", "tb/step=3");
    for (int a = 0; a < (int)(sizeof lens / sizeof *lens); a++) {
        int L = lens[a];
        double ap = avg_path(p, L);
        double bestg = -1;
        int bp = 0, barr = 0, bS = 0, bbram = 0, buram = 0, bfifo = 0;
        double butil = 0;
        for (int c = 0; c < (int)(sizeof pcs / sizeof *pcs); c++) {
            int P = pcs[c];
            if (P > budget) continue;
            int S = (L + P - 1) / P;
            int arrays = budget / P;
            long cyc = cycles_per_pair(L, L, P);
            double util = (double)L * L / ((double)P * cyc);
            int depth = 2 * S * L;
            int fifo = S > 1 ? arrays : 0;
            int bram = arrays * (int)ceil(P * bits / 36.0) * (int)ceil(depth / 1024.0) + fifo;
            int uram = arrays * (int)ceil(P * bits / 72.0) * (int)ceil(depth / 4096.0);
            int ok_b = bram <= 1344;
            int ok_u = uram <= 640 && fifo <= 1344;
            if (!ok_b && !ok_u) continue;
            double g = arrays * (double)L * L / cyc * mhz * 1e6 / 1e9;
            if (g > bestg) {
                bestg = g; bp = P; barr = arrays; bS = S; butil = util;
                bbram = ok_b ? bram : -1;
                buram = ok_u ? uram : -1;
                bfifo = fifo;
            }
        }
        if (bestg < 0) { printf("%5d  no feasible P within BRAM/URAM\n", L); continue; }
        long cyc = cycles_per_pair(L, L, bp);
        char mem[40];
        if (bbram >= 0 && buram >= 0) snprintf(mem, sizeof mem, "B%d or U%d+%d", bbram, buram, bfifo);
        else if (bbram >= 0) snprintf(mem, sizeof mem, "B%d", bbram);
        else snprintf(mem, sizeof mem, "U%d+B%d", buram, bfifo);
        printf("%5d %5d %6d %5d %6.1f %7.1f %-14s %6.0f %9.0f %9.2f %11.2f\n", L, bp, barr, bS, butil * 100,
               bestg, mem, barr * bp * lut_pe / 1000.0, ap, ap * 1 / cyc, ap * 3 / cyc);
    }
    printf("(tb/step columns: traceback cycles per pair divided by compute cycles per pair for one array at the average\n"
           " path length of a 10%% substitution / 6%% indel pair; above 1.0 means one traceback unit per array cannot keep up)\n");
}

int main(void)
{
    nw_params sets[4] = {{2, 1, 3, 1}, {2, 1, 2, 2}, {1, 1, 4, 1}, {5, 4, 6, 2}};
    long cases = 0, score_bad = 0, tb_bad = 0, viol = 0, loose_cases = 0, loose_caught = 0, cyc_bad = 0;
    for (int s = 0; s < 4; s++) {
        for (int it = 0; it < 3000; it++) {
            int m = 1 + (int)(nw_rng() % 40), n;
            char q[64], r[64];
            nw_random_seq(q, m);
            if (it & 1) n = nw_mutate(q, m, r, 10, 6);
            else { n = 1 + (int)(nw_rng() % 40); nw_random_seq(r, n); }
            if (n < 1) { r[0] = 'A'; n = 1; }
            int P = 1 + (int)(nw_rng() % 48);
            uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
            int want = nw_align(&sets[s], q, m, r, n, tb, NULL, NULL, NULL, NULL);
            int G = n > P ? n : P;
            sim_result a = simulate(&sets[s], q, m, r, n, P, G, tb);
            cases++;
            if (a.score != want) score_bad++;
            tb_bad += a.tb_bad;
            viol += a.violations;
            int S = (m + P - 1) / P;
            long expect_last = (long)(S - 1) * G + n - 1 + ((m - 1) % P);
            if (a.last_cycle != expect_last) cyc_bad++;
            if (P > n && S > 1) {
                sim_result b = simulate(&sets[s], q, m, r, n, P, G - 1, NULL);
                loose_cases++;
                if (b.violations > 0) loose_caught++;
            }
            free(tb);
        }
    }
    printf("cycle model vs nw_core.h: %ld pairs; score mismatches %ld; direction-bit mismatches %ld; "
           "schedule violations %ld; last-cycle formula mismatches %ld\n", cases, score_bad, tb_bad, viol, cyc_bad);
    printf("schedule rule tightness: with the next stripe started 1 cycle early (P > n), violations caught in %ld of %ld cases\n",
           loose_caught, loose_cases);

    printf("\nutilisation, one array, square pair (formula validated above):\n");
    static const int ls[] = {100, 150, 250, 300, 500, 1000};
    static const int ps[] = {32, 50, 64, 100, 128, 150, 200, 250, 256};
    printf("%6s", "L\\P");
    for (int c = 0; c < 9; c++) printf("%7d", ps[c]);
    printf("\n");
    for (int a = 0; a < 6; a++) {
        printf("%6d", ls[a]);
        for (int c = 0; c < 9; c++) {
            long cyc = cycles_per_pair(ls[a], ls[a], ps[c]);
            printf("%6.0f%%", 100.0 * ls[a] * ls[a] / ((double)ps[c] * cyc));
        }
        printf("\n");
    }

    sweep(&sets[0], 4, 2048, 280);
    sweep(&sets[0], 2, 2048, 280);
    sweep(&sets[0], 4, 2500, 280);
    return (score_bad || tb_bad || viol || cyc_bad || loose_caught != loose_cases) ? 1 : 0;
}
