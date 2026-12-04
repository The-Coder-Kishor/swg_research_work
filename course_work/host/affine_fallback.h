// CPU fallback for the LP-affine kernel (dphls_lp_affine, -DTB_LP=1): bit-exact C++ port of tools/affine_ref.py
// fill() + traceback(), i.e. the DP-HLS global_affine Gotoh with the kernel's tie rules and r3/TracebackFixedSize FSM.
// Used by host/host_kern_lp.cpp for pairs the kernel flags as Z overflow (tb_i = tb_j = -1, empty stream), and by
// host/test_affine_fallback.cpp (offline check against affine_ref.py). No XRT dependency.
//
// Literal port (do not "fix"):
//   boundary: H(0,0)=0; H(0,j)=H(0,j-1)+ext starting from open (wrapped), I(0,j)=0, D(0,j)=NINF;
//             H(i,0) likewise, I(i,0)=NINF, D(i,0)=0
//   Iopen=H(i,j-1)+open+ext, Iext=I(i,j-1)+open, I = Iopen>Iext ? Iopen : Iext (same for D from (i-1,j))
//   M = H(i-1,j-1)+(q==r?match:mismatch); H = max(I>D?I:D, M) (strict >)
//   ptr = 1 (LEFT) if H==I, else 3 (UP) if H==D, else 2 (DIAG); +4 if !(Iopen>Iext); +8 if !(Dopen>Dext)
//   every value wrapped to ib-bit two's complement (ap_fixed<16,16> under LONG_TILE)
//   traceback from (Q-1,R-1): emits 1 INS / 2 MMI / 3 DEL / 4 NULL, stops after emitting at row 0 or col 0.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <type_traits>
#include <string>
#include <vector>

struct AffinePen {
    int match = 2, mismatch = -3, open = -2, extend = -1;
    int ib = 16;          // integer bits of type_t (16 under LONG_TILE)
    int ninf = -30000;    // NINF (params.h: -30000 under LONG_TILE, else -1024)
};

static inline int64_t aff_wrap(int64_t v, int ib) {
    const int64_t span = int64_t(1) << ib, half = int64_t(1) << (ib - 1);
    int64_t x = (v + half) % span;
    if (x < 0) x += span;
    return x - half;
}

// DP fill into the pointer matrix P[(Q+1)*(R+1)]; returns H(Q,R). W16 = fast path for ib == 16 (int16 wrap by cast,
// int32 arithmetic); otherwise generic modulo wrap in int64. Both compute the same values (tested against affine_ref).
template <bool W16>
static inline int64_t affine_fill(const uint8_t *q, int Q, const uint8_t *r, int R, const AffinePen &p,
                                  std::vector<uint8_t> &P) {
    typedef typename std::conditional<W16, int32_t, int64_t>::type V;
    const int ib = p.ib;
    auto w = [ib](V v) -> V { return W16 ? (V)(int16_t)v : (V)aff_wrap(v, ib); };
    const V ninf = p.ninf, oe = (V)p.open + p.extend, op = p.open, ma = p.match, mi = p.mismatch;
    const size_t W = (size_t)R + 1;
    P.assign((size_t)(Q + 1) * W, 0);
    std::vector<V> Hp(W), Hc(W), Dp(W), Dc(W);
    Hp[0] = 0; Dp[0] = 0;
    V g = p.open;
    for (int j = 1; j <= R; j++) { g = w(g + p.extend); Hp[j] = g; Dp[j] = ninf; }
    V gc = p.open;
    for (int i = 1; i <= Q; i++) {
        gc = w(gc + p.extend);
        Hc[0] = gc; Dc[0] = 0;
        V Il = ninf;  // I(i,0)
        const uint8_t qi = q[i - 1];
        uint8_t *Pr = &P[(size_t)i * W];
        for (int j = 1; j <= R; j++) {
            const V io = w(Hc[j - 1] + oe), ie = w(Il + op);
            const V dop = w(Hp[j] + oe), de = w(Dp[j] + op);
            const bool iob = io > ie, dob = dop > de;
            const V iv = iob ? io : ie, dv = dob ? dop : de;
            const V m = w(Hp[j - 1] + (qi == r[j - 1] ? ma : mi));
            V mx = iv > dv ? iv : dv;
            mx = mx > m ? mx : m;
            Il = iv; Dc[j] = dv; Hc[j] = mx;
            const int d = (mx == iv) ? 1 : (mx == dv) ? 3 : 2;
            Pr[j] = (uint8_t)(d + (iob ? 0 : 4) + (dob ? 0 : 8));
        }
        std::swap(Hp, Hc); std::swap(Dp, Dc);
    }
    return Hp[R];
}

// q, r: base codes (any consistent encoding; the kernel compares 2-bit codes). Returns the traceback stream
// (symbols '1'..'4', without the terminating AL_END) truncated to `cap` symbols; *n_out = full stream length.
// `P` is a caller-owned scratch buffer (resized as needed; reuse it per thread).
static inline std::string affine_fallback(const uint8_t *q, int Q, const uint8_t *r, int R, const AffinePen &p,
                                          size_t cap, size_t *n_out, std::vector<uint8_t> &P,
                                          int64_t *score_out = nullptr) {
    const size_t W = (size_t)R + 1;
    const int64_t hqr = (p.ib == 16 && std::getenv("AFF_FB_GENERIC") == nullptr) ? affine_fill<true>(q, Q, r, R, p, P)
                                                                                  : affine_fill<false>(q, Q, r, R, p, P);
    if (score_out) *score_out = hqr;
    // traceback (affine_ref.traceback)
    std::string out;
    out.reserve(cap < (size_t)(Q + R + 8) ? cap : (size_t)(Q + R + 8));
    size_t n = 0;
    int rr = Q - 1, cc = R - 1;
    const int d0 = P[(size_t)(rr + 1) * W + cc + 1] & 3;
    int state = d0 == 2 ? 0 : (d0 == 3 ? 2 : 1);  // MM=0 INS=1 DEL=2
    while (true) {
        const int pv = P[(size_t)(rr + 1) * W + cc + 1];
        int nav;
        if (state == 0) {
            const int d = pv & 3;
            if (d == 2) nav = 2;
            else if (d == 3) { state = 2; nav = 4; }
            else { state = 1; nav = 4; }
        } else if (state == 2) {
            nav = 3;
            if (((pv >> 3) & 1) == 0) state = 0;
        } else {
            nav = 1;
            if (((pv >> 2) & 1) == 0) state = 0;
        }
        if (n < cap) out.push_back(char('0' + nav));
        n++;
        if (rr <= 0 || cc <= 0) break;
        if (nav == 1) cc--;
        else if (nav == 3) rr--;
        else if (nav == 2) { rr--; cc--; }
    }
    *n_out = n;
    return out;
}

// Kernel-format result fields for one pair as the host prints them: "<tb_i> <tb_j> <full> <stream>", where the
// kernel buffer holds `tbl` = MAXQ+MAXR symbols: stream + AL_END ('0') if it fits, else the first tbl symbols, full=1.
static inline std::string affine_fallback_fields(const uint8_t *q, int Q, const uint8_t *r, int R, const AffinePen &p,
                                                 size_t tbl, std::vector<uint8_t> &P) {
    size_t n = 0;
    std::string s = affine_fallback(q, Q, r, R, p, tbl, &n, P);
    const bool full = n >= tbl;
    if (!full) s.push_back('0');
    return std::to_string(Q - 1) + ' ' + std::to_string(R - 1) + ' ' + (full ? "1 " : "0 ") + s;
}
