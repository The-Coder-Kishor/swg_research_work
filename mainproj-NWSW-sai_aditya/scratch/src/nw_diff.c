#include <stdio.h>
#include "nw_core.h"

typedef struct { int lo, hi; } rng;

static void track(rng *r, int v)
{
    if (v < r->lo) r->lo = v;
    if (v > r->hi) r->hi = v;
}

static int bits_signed(const rng *r)
{
    int b = 1;
    while (!(r->lo >= -(1 << (b - 1)) && r->hi <= (1 << (b - 1)) - 1)) b++;
    return b;
}

typedef struct { rng u, v, xe, yf, eps, phi, d, t1, t2, uL, vU; } ranges;

static void init_ranges(ranges *R)
{
    rng *a = (rng *)R;
    for (int i = 0; i < (int)(sizeof(ranges) / sizeof(rng)); i++) { a[i].lo = 1 << 20; a[i].hi = -(1 << 20); }
}

static int diff_align(const nw_params *p, const char *q, int m, const char *r, int n, uint8_t *tb, ranges *R)
{
    int o = p->open, x = p->ext;
    int *vrow = malloc(sizeof(int) * (n + 2)), *phirow = malloc(sizeof(int) * (n + 2));
    for (int j = 1; j <= n; j++) {
        vrow[j] = j == 1 ? -o : -x;
        phirow[j] = -o;
    }
    int lastsum = 0;
    for (int i = 1; i <= m; i++) {
        int uL = i == 1 ? -o : -x;
        int epsL = -o;
        lastsum = 0;
        for (int j = 1; j <= n; j++) {
            int vU = vrow[j], phiU = phirow[j];
            int s = nw_sub(p, q[i - 1], r[j - 1]);
            int xe_ext = epsL - x, yf_ext = phiU - x;
            int eb = xe_ext > -o, fb = yf_ext > -o;
            int xe = eb ? xe_ext : -o;
            int yf = fb ? yf_ext : -o;
            int t1 = xe + uL, t2 = yf + vU;
            int ge = t1 > s;
            int fw = t2 > s && t2 > t1;
            int d = fw ? t2 : (ge ? t1 : s);
            int dir = fw ? 2 : (ge ? 1 : 0);
            int u = d - vU, v = d - uL;
            int eps = xe - v, phi = yf - u;
            if (tb) tb[(size_t)i * (n + 1) + j] = (uint8_t)(dir | (eb << 2) | (fb << 3));
            if (R) {
                track(&R->u, u); track(&R->v, v); track(&R->xe, xe); track(&R->yf, yf); track(&R->eps, eps);
                track(&R->phi, phi); track(&R->d, d); track(&R->t1, t1); track(&R->t2, t2);
                track(&R->uL, uL); track(&R->vU, vU);
            }
            lastsum += v;
            vrow[j] = v;
            phirow[j] = phi;
            uL = u;
            epsL = eps;
        }
    }
    free(vrow); free(phirow);
    return -(o + (m - 1) * x) + lastsum;
}

int main(void)
{
    nw_params sets[4] = {{2, 1, 3, 1}, {2, 1, 2, 2}, {1, 1, 4, 1}, {5, 4, 6, 2}};
    for (int s = 0; s < 4; s++) {
        long cases = 0, score_bad = 0, bit_bad = 0;
        ranges R;
        init_ranges(&R);
        for (int it = 0; it < 6000; it++) {
            int m = 1 + (int)(nw_rng() % 90), n;
            char q[256], r[256];
            nw_random_seq(q, m);
            int mode = it % 3;
            if (mode == 0) { n = 1 + (int)(nw_rng() % 90); nw_random_seq(r, n); }
            else if (mode == 1) n = nw_mutate(q, m, r, 10, 6);
            else n = nw_mutate(q, m, r, 40, 25);
            if (n < 1) { r[0] = 'A'; n = 1; }
            if (n > 250) continue;
            uint8_t *tb = malloc((size_t)(m + 1) * (n + 1)), *tb2 = malloc((size_t)(m + 1) * (n + 1));
            int want = nw_align(&sets[s], q, m, r, n, tb, NULL, NULL, NULL, NULL);
            int got = diff_align(&sets[s], q, m, r, n, tb2, &R);
            cases++;
            if (want != got) score_bad++;
            for (int i = 1; i <= m; i++)
                for (int j = 1; j <= n; j++)
                    if (tb[(size_t)i * (n + 1) + j] != tb2[(size_t)i * (n + 1) + j]) bit_bad++;
            free(tb); free(tb2);
        }
        printf("set %d (match %d mismatch %d open %d ext %d): %ld pairs, score mismatches %ld, direction-bit mismatches %ld\n",
               s, sets[s].match, sets[s].mismatch, sets[s].open, sets[s].ext, cases, score_bad, bit_bad);
        const char *names[] = {"u", "v", "xe", "yf", "eps", "phi", "D", "t1", "t2", "uL", "vU"};
        rng *a = (rng *)&R;
        printf("   ranges (bits signed):");
        for (int k = 0; k < 11; k++) printf(" %s %d..%d (%d)", names[k], a[k].lo, a[k].hi, bits_signed(&a[k]));
        printf("\n");
    }
    return 0;
}
