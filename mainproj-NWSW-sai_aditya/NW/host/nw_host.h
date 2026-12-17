#ifndef NW_HOST_H
#define NW_HOST_H
/* Host side of the NW (nw_uram) kernel: input packing for a wb-bit stream (wb = 256), result decoding.
   Input record: beat 0 = header (68 bits) + stripe 0 at bit 68; then two stripes per beat (stripes s, s+1 at bit 0 and 2P);
   then the reference, wb/2 bases per beat. Every beat is wb bits (wb/8 bytes). Result format is unchanged from the SW kernel. */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef struct {
    int P;
    int maxn;
    int maxs;
    int ob;
    int wb;
    int opsw;
    int rw;
    int nb;
} nw_hcfg;

typedef struct {
    int tag;
    int score;
    int nops;
    int ei;
    int ej;
} nw_hres;

static inline void nw_hcfg_init(nw_hcfg *c, int P, int maxn, int maxs, int ob, int wb)
{
    c->P = P;
    c->maxn = maxn;
    c->maxs = maxs;
    c->ob = ob;
    c->wb = wb;
    c->opsw = (2 * (maxs * P + maxn) + 63) / 64 * 64;
    c->rw = c->opsw + 63;
    c->nb = (c->rw + ob - 1) / ob;
}

static inline int nw_hstripes(const nw_hcfg *c, int m) { return (m + c->P - 1) / c->P; }
static inline int nw_hrows_last(const nw_hcfg *c, int m) { return m - (nw_hstripes(c, m) - 1) * c->P; }
static inline int nw_hrefbeats(const nw_hcfg *c, int n) { return (n + c->wb / 2 - 1) / (c->wb / 2); }

static inline int nw_hfits(const nw_hcfg *c, int m, int n)
{
    return m >= 1 && m < 8192 && n >= 1 && n <= c->maxn && n < 8192 && nw_hstripes(c, m) <= c->maxs;
}

static inline int nw_hrecord_beats(const nw_hcfg *c, int m, int n)
{
    return 1 + nw_hstripes(c, m) / 2 + nw_hrefbeats(c, n);
}

static inline int nw_hresult_bytes(const nw_hcfg *c) { return c->nb * c->ob / 8; }

static inline void nw_hput(uint8_t *b, int lo, int w, uint64_t v)
{
    for (int k = 0; k < w; k++) {
        int bit = lo + k;
        uint8_t mask = (uint8_t)(1u << (bit & 7));
        if ((v >> k) & 1) b[bit >> 3] |= mask;
        else b[bit >> 3] &= (uint8_t)~mask;
    }
}

static inline uint64_t nw_hget(const uint8_t *b, int lo, int w)
{
    uint64_t v = 0;
    for (int k = 0; k < w; k++) {
        int bit = lo + k;
        v |= (uint64_t)((b[bit >> 3] >> (bit & 7)) & 1) << k;
    }
    return v;
}

static inline size_t nw_hbuild(const nw_hcfg *c, int tag, const uint8_t *q, int m,
                               const uint8_t *r, int n, uint8_t *out)
{
    int B = c->wb / 8;
    int sc = nw_hstripes(c, m);
    int rb = nw_hrefbeats(c, n);
    int qb = sc / 2;
    int total = 1 + qb + rb;
    memset(out, 0, (size_t)total * B);
    nw_hput(out, 0, 13, (uint64_t)m);
    nw_hput(out, 13, 13, (uint64_t)n);
    nw_hput(out, 26, 16, (uint64_t)tag);
    nw_hput(out, 42, 13, (uint64_t)sc);
    nw_hput(out, 55, 13, (uint64_t)nw_hrows_last(c, m));
    for (int k = 0; k < c->P && k < m; k++)
        nw_hput(out, 68 + 2 * k, 2, q[k]);
    for (int s = 1; s < sc; s += 2)
        for (int k = 0; k < 2 * c->P && s * c->P + k < m; k++)
            nw_hput(out + (size_t)B * (1 + s / 2), 2 * k, 2, q[s * c->P + k]);
    for (int w = 0; w < rb; w++)
        for (int k = 0; k < c->wb / 2 && w * (c->wb / 2) + k < n; k++)
            nw_hput(out + (size_t)B * (1 + qb + w), 2 * k, 2, r[w * (c->wb / 2) + k]);
    return (size_t)total * B;
}

static inline int nw_hdecode(const nw_hcfg *c, const uint8_t *buf, nw_hres *res, uint8_t *ops)
{
    res->tag = (int)nw_hget(buf, 0, 16);
    int sc = (int)nw_hget(buf, 16, 16);
    if (sc & 0x8000) sc -= 0x10000;
    res->score = sc;
    res->nops = (int)nw_hget(buf, 32, 13);
    if (res->nops > c->opsw / 2) return -1;
    for (int f = 0; f < res->nops; f++)
        ops[f] = (uint8_t)nw_hget(buf, 45 + c->opsw - 2 * f - 2, 2);
    res->ei = (int)nw_hget(buf, 45 + c->opsw, 9);
    res->ej = (int)nw_hget(buf, 45 + c->opsw + 9, 9);
    return 0;
}

#endif
