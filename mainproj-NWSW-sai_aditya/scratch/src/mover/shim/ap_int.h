#ifndef SHIM_AP_INT_H
#define SHIM_AP_INT_H

#include <stdint.h>
#include <string.h>

template <int W>
struct ap_uint {
    static const int N = (W + 63) / 64;
    uint64_t w[N];

    ap_uint() { memset(w, 0, sizeof w); }
    ap_uint(int v) { memset(w, 0, sizeof w); w[0] = (uint64_t)(int64_t)v; for (int i = 1; i < N; i++) w[i] = v < 0 ? ~0ULL : 0; trim(); }
    ap_uint(uint64_t v) { memset(w, 0, sizeof w); w[0] = v; trim(); }
    template <int W2>
    ap_uint(const ap_uint<W2> &o)
    {
        memset(w, 0, sizeof w);
        for (int i = 0; i < N && i < ap_uint<W2>::N; i++) w[i] = o.w[i];
        trim();
    }

    void trim()
    {
        if (W % 64) w[N - 1] &= ((1ULL << (W % 64)) - 1);
    }

    uint64_t get(int hi, int lo) const
    {
        uint64_t v = 0;
        for (int k = 0; k <= hi - lo; k++) {
            int bit = lo + k;
            v |= ((w[bit / 64] >> (bit % 64)) & 1ULL) << k;
        }
        return v;
    }

    void put(int hi, int lo, uint64_t v)
    {
        for (int k = 0; k <= hi - lo; k++) {
            int bit = lo + k;
            uint64_t m = 1ULL << (bit % 64);
            if ((v >> k) & 1ULL) w[bit / 64] |= m;
            else w[bit / 64] &= ~m;
        }
    }

    struct range_ref {
        ap_uint *p;
        int hi, lo;
        operator uint64_t() const { return p->get(hi, lo); }
        range_ref &operator=(uint64_t v) { p->put(hi, lo, v); return *this; }
    };

    range_ref range(int hi, int lo)
    {
        range_ref r = {this, hi, lo};
        return r;
    }

    uint64_t range(int hi, int lo) const { return get(hi, lo); }

    ap_uint operator>>(int s) const
    {
        ap_uint r;
        int ws = s / 64, bs = s % 64;
        for (int i = 0; i < N; i++) {
            uint64_t v = 0;
            if (i + ws < N) v = w[i + ws] >> bs;
            if (bs && i + ws + 1 < N) v |= w[i + ws + 1] << (64 - bs);
            r.w[i] = v;
        }
        r.trim();
        return r;
    }

    bool operator==(const ap_uint &o) const
    {
        for (int i = 0; i < N; i++) if (w[i] != o.w[i]) return false;
        return true;
    }

    operator uint64_t() const { return w[0]; }
};

#endif
