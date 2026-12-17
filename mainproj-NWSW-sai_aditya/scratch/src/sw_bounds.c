#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nw_core.h"

#define MAXM 200
#define MAXN 256

typedef struct { int lo, hi; } rng_t;

static void rinit(rng_t *r) { r->lo = 1 << 30; r->hi = -(1 << 30); }
static void rg(rng_t *r, int x) { if (x < r->lo) r->lo = x; if (x > r->hi) r->hi = x; }

typedef struct {
    rng_t u, v, d, dc, t1, t2, xc, yc, xn, yn, hab, hdiag;
    long cells, clamps, clamp_bad, bad_h, bad_e, bad_f, bad_score, pairs;
    int clamp_hd_max, clamp_d_min, clamp_d_max;
} stats;

static int H[MAXM + 1][MAXN + 1], E[MAXM + 1][MAXN + 1], F[MAXM + 1][MAXN + 1];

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

static void sw_diff(const nw_params *p, const char *q, int m, const char *r, int n, stats *st)
{
    static int vprev[MAXN + 1], yeprev[MAXN + 1];
    int O = p->open, G = p->ext, best = 0;
    for (int j = 1; j <= n; j++) { vprev[j] = 0; yeprev[j] = -O; }
    for (int i = 1; i <= m; i++) {
        int uL = 0, hab = 0, xe = -O;
        for (int j = 1; j <= n; j++) {
            int vU = vprev[j], ye = yeprev[j];
            int s = nw_sub(p, q[i - 1], r[j - 1]);
            int t1 = xe + uL, t2 = ye + vU;
            int d = imax(s, imax(t1, t2));
            int hdiag = hab - uL;
            int dc = d;
            if (-hdiag > dc) {
                dc = -hdiag;
                st->clamps++;
                if (hdiag > st->clamp_hd_max) st->clamp_hd_max = hdiag;
                if (d < st->clamp_d_min) st->clamp_d_min = d;
                if (d > st->clamp_d_max) st->clamp_d_max = d;
            }
            int u = dc - vU, v = dc - uL;
            int hn = hab + v;
            if (hn != H[i][j]) st->bad_h++;
            if (xe + H[i][j - 1] != E[i][j]) st->bad_e++;
            if (ye + H[i - 1][j] != F[i][j]) st->bad_f++;
            if (hn > best) best = hn;
            int xn = xe - v - G, yn = ye - u - G;
            rg(&st->u, u); rg(&st->v, v); rg(&st->d, d); rg(&st->dc, dc);
            rg(&st->t1, t1); rg(&st->t2, t2);
            rg(&st->xc, xe + O); rg(&st->yc, ye + O);
            rg(&st->xn, xn); rg(&st->yn, yn);
            rg(&st->hab, hab); rg(&st->hdiag, hdiag);
            st->cells++;
            int xe2 = xn < -O ? -O : xn;
            int ye2 = yn < -O ? -O : yn;
            vprev[j] = v; yeprev[j] = ye2;
            uL = u; hab = hn; xe = xe2;
        }
    }
    int ref = 0;
    for (int i = 1; i <= m; i++)
        for (int j = 1; j <= n; j++)
            if (H[i][j] > ref) ref = H[i][j];
    if (ref != best) st->bad_score++;
    st->pairs++;
}

static void fill(char *s, int len, int kind)
{
    static const char alpha[4] = {'A', 'C', 'G', 'T'};
    if (kind == 0) { nw_random_seq(s, len); return; }
    if (kind == 1) { for (int i = 0; i < len; i++) s[i] = alpha[(nw_rng() % 100) < 90 ? 0 : (nw_rng() & 3)]; return; }
    if (kind == 2) { for (int i = 0; i < len; i++) s[i] = alpha[i & 1]; return; }
    for (int i = 0; i < len; i++) s[i] = alpha[i % 3];
}

static void run_pair(const nw_params *p, int type, stats *st)
{
    static char q[MAXM + 8], r[MAXN + 8], tmp[MAXN + 8];
    int m = 20 + (int)(nw_rng() % (MAXM - 19));
    int n = 20 + (int)(nw_rng() % (MAXN - 19));
    switch (type) {
    case 0:
        nw_random_seq(q, m); nw_random_seq(r, n); break;
    case 1:
        nw_random_seq(q, m);
        n = nw_mutate(q, m, tmp, 5, 2); if (n > MAXN) n = MAXN;
        memcpy(r, tmp, n); break;
    case 2:
        nw_random_seq(q, m);
        n = nw_mutate(q, m, tmp, 30, 10); if (n > MAXN) n = MAXN;
        memcpy(r, tmp, n); break;
    case 3:
        fill(q, m, 1); fill(r, n, 1); break;
    case 4:
        m = MAXM; n = MAXN; memset(q, 'A', m); memset(r, 'A', n); break;
    case 5:
        m = MAXM; n = MAXN; memset(q, 'A', m); memset(r, 'C', n); break;
    case 6:
        fill(q, m, 2); fill(r, n, 3); break;
    default:
        fill(q, m, 3); fill(r, n, 3); break;
    }
    sw_ref(p, q, m, r, n);
    sw_diff(p, q, m, r, n, st);
}

int main(int argc, char **argv)
{
    int per = argc > 1 ? atoi(argv[1]) : 2000;
    nw_params sets[4] = {{2, 1, 3, 1}, {2, 1, 2, 2}, {1, 1, 4, 1}, {5, 4, 6, 2}};
    const char *tname[8] = {"random", "similar5/2", "similar30/10", "lowcomplexity", "allmatch", "allmismatch", "repeats", "repeats-shift"};
    int fail = 0;
    for (int si = 0; si < 4; si++) {
        nw_params *p = &sets[si];
        stats all;
        memset(&all, 0, sizeof all);
        rinit(&all.u); rinit(&all.v); rinit(&all.d); rinit(&all.dc); rinit(&all.t1); rinit(&all.t2);
        rinit(&all.xc); rinit(&all.yc); rinit(&all.xn); rinit(&all.yn); rinit(&all.hab); rinit(&all.hdiag);
        all.clamp_hd_max = -1; all.clamp_d_min = 1 << 30; all.clamp_d_max = -(1 << 30);
        printf("set match %d mismatch %d open %d ext %d, %d pairs per type, %d types\n", p->match, p->mismatch, p->open, p->ext, per, 8);
        for (int t = 0; t < 8; t++) {
            int cnt = (t == 4 || t == 5) ? 3 : per;
            for (int k = 0; k < cnt; k++) run_pair(p, t, &all);
            (void)tname;
        }
        printf("  pairs %ld cells %ld  H mismatches %ld  E %ld  F %ld  score %ld\n",
               all.pairs, all.cells, all.bad_h, all.bad_e, all.bad_f, all.bad_score);
        printf("  clamps %ld (%.3f%% of cells), hdiag at clamp max %d, d at clamp min %d max %d\n",
               all.clamps, 100.0 * all.clamps / all.cells, all.clamp_hd_max, all.clamp_d_min, all.clamp_d_max);
        printf("  u [%d,%d] v [%d,%d] d [%d,%d] dc [%d,%d] t1 [%d,%d] t2 [%d,%d]\n",
               all.u.lo, all.u.hi, all.v.lo, all.v.hi, all.d.lo, all.d.hi, all.dc.lo, all.dc.hi,
               all.t1.lo, all.t1.hi, all.t2.lo, all.t2.hi);
        printf("  xc [%d,%d] yc [%d,%d] xn [%d,%d] yn [%d,%d] hab [%d,%d] hdiag [%d,%d]\n",
               all.xc.lo, all.xc.hi, all.yc.lo, all.yc.hi, all.xn.lo, all.xn.hi, all.yn.lo, all.yn.hi,
               all.hab.lo, all.hab.hi, all.hdiag.lo, all.hdiag.hi);
        int exact = !(all.bad_h || all.bad_e || all.bad_f || all.bad_score);
        int fits4 = all.u.lo >= -8 && all.u.hi <= 7 && all.v.lo >= -8 && all.v.hi <= 7;
        int fits2 = all.xc.lo >= 0 && all.xc.hi <= 3 && all.yc.lo >= 0 && all.yc.hi <= 3;
        int fits6 = all.d.lo >= -32 && all.d.hi <= 31 && all.t1.lo >= -32 && all.t1.hi <= 31 &&
                    all.t2.lo >= -32 && all.t2.hi <= 31 && all.xn.lo >= -32 && all.xn.hi <= 31 &&
                    all.yn.lo >= -32 && all.yn.hi <= 31;
        printf("  exact vs reference: %s; u,v fit 4-bit signed: %s; xc,yc fit 2 bits: %s; intermediates fit 6-bit signed: %s\n",
               exact ? "yes" : "NO", fits4 ? "yes" : "NO", fits2 ? "yes" : "NO", fits6 ? "yes" : "NO");
        if (!exact) fail = 1;
        if (si == 0 && !(fits4 && fits2 && fits6)) fail = 1;
    }
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
