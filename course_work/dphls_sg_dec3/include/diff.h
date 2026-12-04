// dphls_diff FAST_DIFF: difference-recurrence PE for the global-linear kernel (notes/diffpe/NOTES.md).
//
// Each PE carries, instead of the 16-bit score H, the two score differences of its last cell
//   V(i,j) = H(i,j) - H(i-1,j)   (vertical: stays in the PE, it is the next cell's "left" input)
//   U(i,j) = H(i,j) - H(i,j-1)   (horizontal: goes to the PE below, it is that PE's "up" input)
// stored offset by the gap: v = V - g, u = U - g, both in [0, R] with R = max(match, mismatch) - 2*gap.
// Relative to the diagonal score D = H(i-1,j-1) the three candidates are
//   ins = left + g = D + V(i,j-1) + g = D + (x + 2g)      x = v of the left cell
//   del = up + g   = D + U(i-1,j) + g = D + (y + 2g)      y = u of the upper cell
//   mt  = D + s                        = D + (sm + 2g)     sm = s - 2g, s = match or mismatch
// so subtracting D + 2g from all three (a monotone shift) leaves x, y, sm: every strict compare, hence DP-HLS's tie
// order (max = ins; if (max < mt) diag; if (max < del) up), is unchanged, and
//   Z = max(x, sm, y) (= H(i,j) - D - 2g),  v' = Z - y,  u' = Z - x.
// Range (induction over cells; boundaries v = u = 0): Z >= x, y gives v', u' >= 0; Z <= max(x, y, sm) <= R gives
// v', u' <= R. So the arithmetic is exact modulo 2^FAST_DIFF_W whenever R <= 2^FAST_DIFF_W - 1 (DiffScoringFits).
// sm below 0 (mismatch < 2g: a mismatch never beats an insertion) is clamped to -1, which changes no compare
// (x, y >= 0), so sm needs one sign bit: FAST_DIFF_W + 1 bits.
#ifndef DP_HLS_DIFF_H
#define DP_HLS_DIFF_H

#include <ap_int.h>

#ifndef FAST_DIFF_W
#define FAST_DIFF_W 3  // match 2 / mismatch -3 / gap -1: R = 4
#endif

typedef ap_uint<FAST_DIFF_W> diff_t;        // v or u (difference - gap)
typedef ap_int<FAST_DIFF_W + 1> diff_sm_t;  // s - 2g, clamped to [-1, 2^W - 1]
typedef diff_t diff_vec_t[PE_NUM];

#define DIFF_TB_LEFT (tbp_t) 0b01
#define DIFF_TB_DIAG (tbp_t) 0b10
#define DIFF_TB_UP (tbp_t) 0b11

// Admission check for the host (integer penalties): the differences fit FAST_DIFF_W bits iff
// max(match, mismatch) - 2 * gap <= 2^FAST_DIFF_W - 1. (A negative left side is fine: then every v, u is 0.)
inline bool DiffScoringFits(int match, int mismatch, int gap)
{
    const int R = (match > mismatch ? match : mismatch) - 2 * gap;
    return R <= (1 << FAST_DIFF_W) - 1;
}

// dphls_sg_diff (semi-global short-long): the row above chunk 0 is H(-1,j) = 0, so U = 0 and u = -gap. The range
// induction needs every boundary u in [0, R]: -gap >= 0 (gap <= 0) and -gap <= R = max(a,b) - 2gap, i.e.
// max(a,b) >= gap (always true for gap <= 0 <= max(a,b); checked anyway).
inline bool DiffScoringFitsSG(int match, int mismatch, int gap)
{
    const int mx = match > mismatch ? match : mismatch;
    return DiffScoringFits(match, mismatch, gap) && gap <= 0 && mx >= gap;
}
inline diff_t DiffRow0(int gap)
{
#pragma HLS inline
    return (diff_t)(-gap);
}

// s - 2g for one substitution score, clamped to the representable [-1, 2^W - 1] (the upper clamp is never active
// for an admitted scoring).
inline diff_sm_t DiffSm(int s, int gap)
{
#pragma HLS inline
    int v = s - 2 * gap;
    if (v < -1) v = -1;
    if (v > (1 << FAST_DIFF_W) - 1) v = (1 << FAST_DIFF_W) - 1;
    return (diff_sm_t)v;
}

// One cell. x: v of the left cell (own register), y: u of the upper cell (from the PE above).
inline void DiffPE(const char_t q, const char_t r, const diff_t x, const diff_t y,
                   const diff_sm_t sm_match, const diff_sm_t sm_mismatch,
                   diff_t &v_out, diff_t &u_out, tbp_t &tbp)
{
#pragma HLS inline
    const diff_sm_t sm = (q == r) ? sm_match : sm_mismatch;
    const diff_sm_t xs = (diff_sm_t)x, ys = (diff_sm_t)y;
    // same three compares as FAST_PE, all in parallel (strict <, DP-HLS order: left, then diag, then up)
    const bool c1 = xs < sm;   // ins < mt
    const bool c2a = x < y;    // ins < del
    const bool c2b = sm < ys;  // mt < del
    const bool to_up = c1 ? c2b : c2a;
    const diff_t z = to_up ? y : (c1 ? (diff_t)sm : x);  // sm >= 0 when selected (c1: sm > x >= 0)
    v_out = (diff_t)(z - y);
    u_out = (diff_t)(z - x);
    tbp = to_up ? DIFF_TB_UP : (c1 ? DIFF_TB_DIAG : DIFF_TB_LEFT);
}


// dphls_sg_chase2 SG_TAP: DiffPE with the diagonal compare gated by `live` (the PE holds a query row). For a dead PE
// (row past the query in the last strip) with x = 0: c1 = false -> to_up = (0 < y) -> z = y if y > 0, else z = x = 0 = y;
// so z = y, u_out = z - x = y and v_out = z - y = 0 (x stays 0 by induction from v_reg = 0). The dead rows are a
// one-wavefront-per-PE delay line for the u of the last query row: PE PE_NUM-1 at wavefront w outputs u(Q-1, w-PE_NUM+1).
// For a live PE the result is DiffPE's exactly. SG_TAP_NOGATE (mutation): no gate.
inline void DiffPEL(const char_t q, const char_t r, const diff_t x, const diff_t y,
                    const diff_sm_t sm_match, const diff_sm_t sm_mismatch, const bool live,
                    diff_t &v_out, diff_t &u_out, tbp_t &tbp)
{
#pragma HLS inline
    const diff_sm_t sm = (q == r) ? sm_match : sm_mismatch;
    const diff_sm_t xs = (diff_sm_t)x, ys = (diff_sm_t)y;
#ifdef SG_TAP_NOGATE
    const bool c1 = xs < sm;
#else
    const bool c1 = live && (xs < sm);
#endif
    const bool c2a = x < y;
    const bool c2b = sm < ys;
    const bool to_up = c1 ? c2b : c2a;
    const diff_t z = to_up ? y : (c1 ? (diff_t)sm : x);
    v_out = (diff_t)(z - y);
    u_out = (diff_t)(z - x);
    tbp = to_up ? DIFF_TB_UP : (c1 ? DIFF_TB_DIAG : DIFF_TB_LEFT);
}

#endif
