#ifndef NW_CORE_H
#define NW_CORE_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int match;
    int mismatch;
    int open;
    int ext;
} nw_params;

#define NW_NEG (-(1 << 28))

static inline int nw_sub(const nw_params *p, char a, char b)
{
    return a == b ? p->match : -p->mismatch;
}

static int nw_align(const nw_params *p, const char *q, int m, const char *r, int n,
                    uint8_t *tb, char *ops, int *oplen, int *lo, int *hi)
{
    int w = n + 1;
    int *hprev = malloc(sizeof(int) * w), *hcur = malloc(sizeof(int) * w);
    int *fprev = malloc(sizeof(int) * w), *fcur = malloc(sizeof(int) * w);
    int mn = 0, mx = 0;
    hprev[0] = 0;
    fprev[0] = NW_NEG;
    for (int j = 1; j <= n; j++) {
        hprev[j] = -(p->open + (j - 1) * p->ext);
        fprev[j] = NW_NEG;
        if (hprev[j] < mn) mn = hprev[j];
    }
    for (int i = 1; i <= m; i++) {
        hcur[0] = -(p->open + (i - 1) * p->ext);
        fcur[0] = hcur[0];
        if (hcur[0] < mn) mn = hcur[0];
        int e = NW_NEG;
        for (int j = 1; j <= n; j++) {
            int e_open = hcur[j - 1] - p->open;
            int e_ext = e - p->ext;
            int e_bit = e_ext > e_open;
            e = e_bit ? e_ext : e_open;
            int f_open = hprev[j] - p->open;
            int f_ext = fprev[j] - p->ext;
            int f_bit = f_ext > f_open;
            int f = f_bit ? f_ext : f_open;
            int h = hprev[j - 1] + nw_sub(p, q[i - 1], r[j - 1]);
            int dir = 0;
            if (e > h) { h = e; dir = 1; }
            if (f > h) { h = f; dir = 2; }
            hcur[j] = h;
            fcur[j] = f;
            if (tb) tb[(size_t)i * w + j] = (uint8_t)(dir | (e_bit << 2) | (f_bit << 3));
            if (h < mn) mn = h;
            if (h > mx) mx = h;
            if (e > NW_NEG / 2 && e < mn) mn = e;
            if (f > NW_NEG / 2 && f < mn) mn = f;
            if (e > mx) mx = e;
            if (f > mx) mx = f;
        }
        int *t = hprev; hprev = hcur; hcur = t;
        t = fprev; fprev = fcur; fcur = t;
    }
    int score = hprev[n];
    if (lo) *lo = mn;
    if (hi) *hi = mx;
    if (tb && ops) {
        int i = m, j = n, state = 0, len = 0;
        while (i > 0 || j > 0) {
            if (i == 0) { ops[len++] = 'E'; j--; continue; }
            if (j == 0) { ops[len++] = 'F'; i--; continue; }
            uint8_t b = tb[(size_t)i * w + j];
            if (state == 0) {
                int d = b & 3;
                if (d == 0) { ops[len++] = 'M'; i--; j--; continue; }
                state = d;
            }
            if (state == 1) {
                ops[len++] = 'E';
                j--;
                state = ((b >> 2) & 1) ? 1 : 0;
            } else {
                ops[len++] = 'F';
                i--;
                state = ((b >> 3) & 1) ? 2 : 0;
            }
        }
        for (int a = 0, z = len - 1; a < z; a++, z--) {
            char c = ops[a]; ops[a] = ops[z]; ops[z] = c;
        }
        *oplen = len;
    }
    free(hprev); free(hcur); free(fprev); free(fcur);
    return score;
}

static int nw_rescore(const nw_params *p, const char *q, int m, const char *r, int n,
                      const char *ops, int len)
{
    int qi = 0, ri = 0, score = 0;
    char prev = 0;
    for (int k = 0; k < len; k++) {
        char c = ops[k];
        if (c == 'M') {
            if (qi >= m || ri >= n) return NW_NEG;
            score += nw_sub(p, q[qi], r[ri]);
            qi++; ri++;
        } else if (c == 'E') {
            if (ri >= n) return NW_NEG;
            score -= (prev == 'E') ? p->ext : p->open;
            ri++;
        } else {
            if (qi >= m) return NW_NEG;
            score -= (prev == 'F') ? p->ext : p->open;
            qi++;
        }
        prev = c;
    }
    if (qi != m || ri != n) return NW_NEG;
    return score;
}

static uint64_t nw_rng_state = 88172645463325252ULL;

static inline uint64_t nw_rng(void)
{
    uint64_t x = nw_rng_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    nw_rng_state = x;
    return x;
}

static inline void nw_random_seq(char *s, int len)
{
    static const char alpha[4] = {'A', 'C', 'G', 'T'};
    for (int i = 0; i < len; i++) s[i] = alpha[nw_rng() & 3];
}

static inline int nw_mutate(const char *src, int len, char *dst, int sub_pct, int indel_pct)
{
    static const char alpha[4] = {'A', 'C', 'G', 'T'};
    int o = 0;
    for (int i = 0; i < len; i++) {
        int roll = (int)(nw_rng() % 100);
        if (roll < indel_pct) {
            if (nw_rng() & 1) continue;
            dst[o++] = alpha[nw_rng() & 3];
        }
        if ((int)(nw_rng() % 100) < sub_pct) dst[o++] = alpha[nw_rng() & 3];
        else dst[o++] = src[i];
    }
    return o;
}

#endif
