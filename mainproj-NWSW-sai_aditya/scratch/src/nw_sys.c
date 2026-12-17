#include <stdio.h>
#include <math.h>
#include "nw_core.h"

typedef struct { int m, n, steps; } pairrec;

typedef struct {
    pairrec *v;
    int cnt, mmax, nmax;
    double avg_steps, avg_cells;
    char name[48];
} workload;

typedef struct {
    int bits;
    double lut_pe, lut_arr, lut_tb, lut_cap, mhz, cps;
    int tbfix, pe_budget, bram_cap, uram_cap;
} cfg;

typedef struct { double rate, ideal, tbr; } simres;

typedef struct {
    double g, util, eff, tbr, lut_k;
    int P, Nb, U, A, bram, uram, ok;
} best_t;

static const nw_params prm = {2, 1, 3, 1};

static long cycles_per_pair(int m, int n, int P)
{
    int S = (m + P - 1) / P;
    int G = n > P ? n : P;
    return (long)(S - 1) * G + n;
}

static void build_pool(workload *w, const char *name, int cnt, int lo, int hi, int similar)
{
    snprintf(w->name, sizeof w->name, "%s", name);
    w->v = malloc(cnt * sizeof(pairrec));
    w->cnt = cnt;
    w->mmax = w->nmax = 0;
    double ts = 0, tc = 0;
    for (int k = 0; k < cnt; k++) {
        int m = lo == hi ? lo : lo + (int)(nw_rng() % (hi - lo + 1));
        char *q = malloc(m), *r = malloc(2 * m + 2);
        nw_random_seq(q, m);
        int n;
        if (similar) {
            n = nw_mutate(q, m, r, 10, 6);
            if (n < 1) { r[0] = 'A'; n = 1; }
        } else {
            n = m;
            nw_random_seq(r, n);
        }
        uint8_t *tb = malloc((size_t)(m + 1) * (n + 1));
        char *ops = malloc(m + n + 2);
        int len = 0;
        nw_align(&prm, q, m, r, n, tb, ops, &len, NULL, NULL);
        w->v[k].m = m; w->v[k].n = n; w->v[k].steps = len;
        if (m > w->mmax) w->mmax = m;
        if (n > w->nmax) w->nmax = n;
        ts += len; tc += (double)m * n;
        free(q); free(r); free(tb); free(ops);
    }
    w->avg_steps = ts / cnt;
    w->avg_cells = tc / cnt;
}

static simres sim_array(const workload *w, int P, int Nb, int U, double cps, int tbfix)
{
    double buf_free[8] = {0}, tu_free[8] = {0};
    int npairs = w->cnt * (w->cnt >= 100 ? 8 : 40);
    int k0 = npairs / 5;
    double Ta = 0, T0 = 0, cells = 0, sumc = 0, sumtb = 0, sumcells = 0;
    for (int k = 0; k < npairs; k++) {
        const pairrec *p = &w->v[k % w->cnt];
        long c = cycles_per_pair(p->m, p->n, P);
        int b = 0;
        for (int i = 1; i < Nb; i++) if (buf_free[i] < buf_free[b]) b = i;
        double start = Ta > buf_free[b] ? Ta : buf_free[b];
        double end = start + c;
        Ta = end;
        double ready = end + ((p->m - 1) % P) + 1;
        int u = 0;
        for (int i = 1; i < U; i++) if (tu_free[i] < tu_free[u]) u = i;
        double tbs = ready > tu_free[u] ? ready : tu_free[u];
        double tbd = p->steps * cps + tbfix;
        tu_free[u] = tbs + tbd;
        buf_free[b] = tbs + tbd;
        if (k == k0) T0 = start;
        if (k >= k0) {
            cells += (double)p->m * p->n;
            sumc += c;
            sumtb += tbd;
            sumcells += (double)p->m * p->n;
        }
    }
    simres r;
    r.rate = cells / (Ta - T0);
    r.ideal = sumcells / sumc;
    r.tbr = sumtb / sumc;
    return r;
}

static best_t search(const workload *w, const cfg *c)
{
    static const int pcs[] = {8, 10, 16, 20, 25, 32, 40, 50, 64, 75, 80, 100, 125, 128, 150, 160, 200,
                              250, 256, 300, 400, 500, 512, 1000, 1024, 2000};
    best_t best;
    memset(&best, 0, sizeof best);
    for (int ip = 0; ip < (int)(sizeof pcs / sizeof *pcs); ip++) {
        int P = pcs[ip];
        if (P > c->pe_budget) continue;
        int S = (w->mmax + P - 1) / P;
        for (int Nb = 2; Nb <= 4; Nb++) {
            for (int U = 1; U <= Nb && U <= 3; U++) {
                double lut_arr = P * c->lut_pe + c->lut_arr + U * c->lut_tb;
                int A = (int)floor(c->lut_cap / lut_arr);
                if (A > c->pe_budget / P) A = c->pe_budget / P;
                int depth = Nb * S * w->nmax;
                int B = (int)ceil(P * c->bits / 36.0) * (int)ceil(depth / 1024.0);
                int Um = (int)ceil(P * c->bits / 72.0) * (int)ceil(depth / 4096.0);
                int f = S > 1 ? (int)ceil(w->nmax / 1024.0) : 0;
                int found = 0, bram = 0, uram = 0;
                for (; A >= 1; A--) {
                    int x = Um > 0 ? c->uram_cap / Um : 0;
                    if (x > A) x = A;
                    int rest = A - x;
                    if (rest * B + A * f <= c->bram_cap) { found = 1; bram = rest * B + A * f; uram = x * Um; break; }
                }
                if (!found) continue;
                simres r = sim_array(w, P, Nb, U, c->cps, c->tbfix);
                double g = A * r.rate * c->mhz / 1e3;
                if (g > best.g) {
                    best.g = g; best.P = P; best.Nb = Nb; best.U = U; best.A = A;
                    best.util = r.rate / P; best.eff = r.rate / r.ideal; best.tbr = r.tbr;
                    best.lut_k = A * lut_arr / 1000.0; best.bram = bram; best.uram = uram; best.ok = 1;
                }
            }
        }
    }
    return best;
}

static void print_row(const workload *w, const best_t *b)
{
    if (!b->ok) { printf("%-22s  no feasible config\n", w->name); return; }
    printf("%-22s %5d %4d %3d %6d %6.1f %5.0f%% %7.2f %7.1f %6d %5d %8.1f\n", w->name, b->P, b->Nb, b->U, b->A,
           b->util * 100, b->eff * 100, b->tbr, b->lut_k, b->bram, b->uram, b->g);
}

static void header(void)
{
    printf("%-22s %5s %4s %3s %6s %6s %6s %7s %7s %6s %5s %8s\n", "workload", "P", "bufs", "tbu", "arrays",
           "util%", "eff%", "tb/comp", "LUT(K)", "BRAM", "URAM", "GCUPS");
}

int main(void)
{
    cfg base = {4, 62, 1000, 0, 0.7 * 872000, 280, 3, 16, 2560, 1344, 640};

    workload W[10];
    build_pool(&W[0], "L=100 similar", 64, 100, 100, 1);
    build_pool(&W[1], "L=150 similar", 64, 150, 150, 1);
    build_pool(&W[2], "L=250 similar", 64, 250, 250, 1);
    build_pool(&W[3], "L=500 similar", 32, 500, 500, 1);
    build_pool(&W[4], "L=1000 similar", 8, 1000, 1000, 1);
    build_pool(&W[5], "L=2000 similar", 4, 2000, 2000, 1);
    build_pool(&W[6], "L=100-300 mixed", 200, 100, 300, 1);
    build_pool(&W[7], "L=150 unrelated", 64, 150, 150, 0);
    build_pool(&W[8], "L=500 unrelated", 32, 500, 500, 0);

    printf("workload path statistics (measured, CPU reference, score set 2/1/3/1):\n");
    for (int i = 0; i < 9; i++)
        printf("  %-18s pairs %3d  avg path %7.1f steps  avg cells %9.0f  steps/length %.2f\n", W[i].name, W[i].cnt,
               W[i].avg_steps, W[i].avg_cells, W[i].avg_steps / sqrt(W[i].avg_cells));

    simres chk = sim_array(&W[1], 25, 2, 1, 0, 0);
    printf("\nself-check: L=150, P=25, traceback free: simulated %.3f cells/cycle, ideal %.3f (P x util), must be equal\n",
           chk.rate, chk.ideal);

    printf("\n== reference design (from the lecture slides, reported) ==\n");
    printf("FPGASW on XC7VX485T: 512 PEs, 200 MHz, 105.9 GCUPS, 57,870 slices (76%%), 896 BRAM (87%%), 44 W, includes traceback\n");
    printf("PE x clock = %.1f GCUPS, so the reported figure is %.1f%% of PE x clock (check how the paper counts)\n",
           512 * 0.2, 105.9 / (512 * 0.2) * 100);
    printf("per PE: %.0f slices, at most %.0f LUT sites (4 per slice, includes DDR3 controller, FIFOs, traceback), %.2f BRAM36\n",
           57870.0 / 512, 57870.0 * 4 / 512, 896.0 / 512);
    printf("target 500 GCUPS = %.2fx the reference; PE count x%.1f at 2048 PEs, clock x%.2f at 280 MHz, together x%.1f\n",
           500 / 105.9, 2048 / 512.0, 280 / 200.0, 2048 / 512.0 * 1.4);
    printf("slide bound check: P <= Bd/(2f) with 9.6 GB/s, 100 MHz, 2 bits: %.0f PEs (slide: about 384)\n",
           9.6e9 * 8 / (2 * 100e6));

    printf("\n== off-chip direction writes (FPGASW style) on the U50, model ==\n");
    printf("direction write bandwidth for 2048 PEs at 280 MHz: %.0f GB/s at 2 bits/cell, %.0f GB/s at 4 bits/cell\n",
           2048 * 280e6 * 2 / 8 / 1e9, 2048 * 280e6 * 4 / 8 / 1e9);
    printf("PEs one HBM pseudo-channel (12.5 GB/s measured in the GEMM work) can feed at 280 MHz: %.0f at 2 bits, %.0f at 4 bits\n",
           12.5e9 * 8 / (2 * 280e6), 12.5e9 * 8 / (4 * 280e6));
    printf("(CLAUDE.md figures: 316 GB/s measured peak, 201 GB/s nominal; writes only, reads for traceback not counted)\n");

    printf("\n== best configuration per workload: affine, 4 bits/cell, %.0f LUT/PE, %.0f LUT/array, %.0f LUT/tb unit, "
           "LUT cap %.0fK, %.0f MHz, %.0f cycles/tb step ==\n",
           base.lut_pe, base.lut_arr, base.lut_tb, base.lut_cap / 1000, base.mhz, base.cps);
    header();
    for (int i = 0; i < 9; i++) {
        best_t b = search(&W[i], &base);
        print_row(&W[i], &b);
    }
    printf("(eff%% = simulated throughput over the no-stall throughput; tb/comp = traceback time over compute time per pair per array)\n");

    printf("\n== same, 85%% LUT cap instead of 70%% ==\n");
    header();
    {
        cfg c = base;
        c.lut_cap = 0.85 * 872000;
        for (int i = 0; i < 9; i++) {
            best_t b = search(&W[i], &c);
            print_row(&W[i], &b);
        }
    }

    printf("\n== sensitivity of GCUPS (best P, buffers, tb units chosen per cell) ==\n");
    const int sw[3] = {1, 6, 7};
    for (int t = 0; t < 3; t++) {
        const workload *w = &W[sw[t]];
        printf("\n%s\n", w->name);
        printf("%-34s %8s %8s %8s\n", "", "200 MHz", "250 MHz", "280 MHz");
        double luts[3] = {60, 100, 250};
        int bitsv[3] = {4, 4, 4};
        for (int a = 0; a < 3; a++) {
            for (int cp = 0; cp < 3; cp++) {
                double cpsv[3] = {1, 3, 6};
                char lab[64];
                snprintf(lab, sizeof lab, "%.0f LUT/PE, %d bits, %.0f cyc/step", luts[a], bitsv[a], cpsv[cp]);
                printf("%-34s", lab);
                for (int f = 0; f < 3; f++) {
                    cfg c = base;
                    c.lut_pe = luts[a]; c.bits = bitsv[a]; c.cps = cpsv[cp];
                    c.mhz = f == 0 ? 200 : f == 1 ? 250 : 280;
                    best_t b = search(w, &c);
                    printf(" %5.0f/%-2d", b.g, b.ok ? b.P : 0);
                }
                printf("\n");
            }
        }
        cfg c = base;
        c.bits = 2;
        best_t b = search(w, &c);
        printf("%-34s %8s %8s %5.0f/%-2d\n", "250 LUT/PE, 2 bits (affine in 2)", "", "", b.g, b.P);
    }
    printf("\n(cell = GCUPS / P of the best array; 60 LUT/PE is the routed hand-RTL chain, 250 is the earlier estimate)\n");
    return 0;
}
