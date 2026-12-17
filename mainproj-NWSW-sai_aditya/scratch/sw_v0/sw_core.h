#ifndef SW_CORE_H
#define SW_CORE_H

#include "nw_core.h"

#ifndef SW_P
#define SW_P 25
#endif

static int sw_align(const nw_params *p, const char *q, int m, const char *r, int n,
                    uint8_t *tb, char *ops, int *oplen, int *bi_out, int *bj_out)
{
    int w = n + 1;
    int *hprev = calloc(w, sizeof(int)), *hcur = calloc(w, sizeof(int));
    int *fprev = malloc(sizeof(int) * w), *fcur = malloc(sizeof(int) * w);
    int best = 0, bi = 0, bj = 0;
    long bkey = 0;
    for (int j = 0; j <= n; j++) fprev[j] = NW_NEG;
    hcur[0] = 0;
    fcur[0] = NW_NEG;
    for (int i = 1; i <= m; i++) {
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
            if (h < 0) { h = 0; dir = 3; }
            hcur[j] = h;
            fcur[j] = f;
            if (tb) tb[(size_t)i * w + j] = (uint8_t)(dir | (e_bit << 2) | (f_bit << 3));
            if (h > 0) {
                long key = ((long)((i - 1) / SW_P) * n + (j - 1)) * SW_P + (i - 1) % SW_P;
                if (h > best || (h == best && key < bkey)) { best = h; bi = i; bj = j; bkey = key; }
            }
        }
        int *t = hprev; hprev = hcur; hcur = t;
        t = fprev; fprev = fcur; fcur = t;
        hcur[0] = 0;
        fcur[0] = NW_NEG;
    }
    if (bi_out) *bi_out = bi;
    if (bj_out) *bj_out = bj;
    if (tb && ops) {
        int i = bi, j = bj, state = 0, len = 0;
        while (i > 0 && j > 0) {
            uint8_t b = tb[(size_t)i * w + j];
            int est = state == 0 ? (b & 3) : state;
            if (est == 3) break;
            if (est == 0) { ops[len++] = 'M'; i--; j--; state = 0; }
            else if (est == 1) { ops[len++] = 'E'; j--; state = ((b >> 2) & 1) ? 1 : 0; }
            else { ops[len++] = 'F'; i--; state = ((b >> 3) & 1) ? 2 : 0; }
        }
        for (int a = 0, z = len - 1; a < z; a++, z--) {
            char c = ops[a]; ops[a] = ops[z]; ops[z] = c;
        }
        *oplen = len;
    }
    free(hprev); free(hcur); free(fprev); free(fcur);
    return best;
}

static int sw_rescore(const nw_params *p, const char *q, int m, const char *r, int n,
                      int bi, int bj, const char *ops, int len)
{
    int qc = 0, rc = 0;
    for (int k = 0; k < len; k++) {
        if (ops[k] == 'M') { qc++; rc++; }
        else if (ops[k] == 'E') rc++;
        else qc++;
    }
    int qi = bi - qc, ri = bj - rc;
    if (qi < 0 || ri < 0 || bi > m || bj > n) return NW_NEG;
    int score = 0;
    char prev = 0;
    for (int k = 0; k < len; k++) {
        char c = ops[k];
        if (c == 'M') {
            score += nw_sub(p, q[qi], r[ri]);
            qi++; ri++;
        } else if (c == 'E') {
            score -= (prev == 'E') ? p->ext : p->open;
            ri++;
        } else {
            score -= (prev == 'F') ? p->ext : p->open;
            qi++;
        }
        prev = c;
    }
    return score;
}

#endif
