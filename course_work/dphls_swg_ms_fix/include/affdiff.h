// dphls_affine_diff FAST_ADIFF: difference-recurrence PE for the DP-HLS global affine (Gotoh) kernel
// (notes/affine_diff/NOTES.md; model notes/research/models/affdiff4.py; FINDINGS2 Q1).
//
// DP-HLS global affine, cell (i,j) (0-based), fields op = penalties.open, ext = penalties.extend, oe = op + ext:
//   Iopen = H(i,j-1) + oe, Iext = I(i,j-1) + op, I = Iopen > Iext ? Iopen : Iext   (I-extend flag = !(Iopen > Iext))
//   Dopen = H(i-1,j) + oe, Dext = D(i-1,j) + op, D likewise                       (D-extend flag = !(Dopen > Dext))
//   M = H(i-1,j-1) + s;  H = max(I, D, M);  pointer LEFT if H == I, else UP if H == D, else DIAG.
// Everything relative to the diagonal score D0 = H(i-1,j-1) (a common shift: every compare and tie is unchanged):
//   ci = I - D0 = vL + xL     vL = V(i,j-1) = H(i,j-1) - H(i-1,j-1)  (own register: the left cell's vertical diff)
//                             xL = max(oe, I(i,j-1) - H(i,j-1) + op) (own register, from the left cell)
//   cd = D - D0 = uU + yU     uU = U(i-1,j) = H(i-1,j) - H(i-1,j-1)  (from the PE above: its horizontal diff)
//                             yU = max(oe, D(i-1,j) - H(i-1,j) + op) (from the PE above)
//   z  = H - D0 = max(ci, cd, s)
// Outputs: V(i,j) = z - uU (stays: next cell's vL), U(i,j) = z - vL (to the PE below),
//   x' = max(oe, ci - z + op), I-extend flag of cell (i,j+1) = (ci - z + op >= oe)  <=>  z - ci <= q   (q = -ext)
//   y' = max(oe, cd - z + op), D-extend flag of cell (i+1,j) = (cd - z <= q)
// The stored pointer of (i,j) = H source | the two flags carried INTO the cell (computed by its left/upper cell).
// Boundaries (stock InitRow/InitCol: H(-1,j) = op + (j+1) ext, H(i,-1) = op + (i+1) ext, corner 0, I(i,-1) = D(-1,j)
// = NINF so "open" always wins there): left column V = oe for row 0, ext for later rows, x = oe, flag 0 (open);
// row -1: U = oe for column 0, ext for later columns, y = oe, flag 0.
// Ranges (|ext| <= |op|, A = max(match, mismatch), e = -op, q = -ext): u, v in [-(q+e), A+q+e], x, y in [-(q+e), -e]
// (boundary rows included: row 0 V <= A + q needs q <= e); ci, cd in [-2(q+e), A+q]; z in [-2(q+e), A];
// z - ci in [0, A + 2(q+e)]. s below -2(q+e) never wins and is clamped to -2(q+e) - 1 (no compare changes).
#ifndef DP_HLS_AFFDIFF_H
#define DP_HLS_AFFDIFF_H

#include <ap_int.h>
#ifndef __SYNTHESIS__
#include <cstdio>
#include <cstdlib>
#endif

#ifdef SWG_FIXED_SC
// [dphls_swg_ms_fix] SWG_FIXED_SC: compile-time scoring for the SWG-long (local affine) fill (notes/swg_lfix/NOTES.md).
// One bitstream per scoring: SWG_FM / SWG_FX / SWG_FO / SWG_FE = match / mismatch / open / extend in the host sign
// convention (open, extend <= 0; a gap of length k costs open + k * extend). The fill's scoring values become
// constants and every cell field gets the exact width of its range for that scoring:
//   u, v, x, y in [oe, A - oe] (W = FAST_ADIFF_W);  ci, cd, z, s', t in [2 oe - 1, A] (ADIFF_SW);
//   z - ci, k_q in [0, max(A - 2 oe, -open)] (ADIFF_DW);  ci + k_q compare sums (ADIFF_FW).
// (oe = open + extend, A = max(match, mismatch).) The penalties port is still read; the fill ignores it and the
// testbench / host refuse any other scoring (SWGFixAdmit).
#if !defined(SWG_FM) || !defined(SWG_FX) || !defined(SWG_FO) || !defined(SWG_FE)
#error "SWG_FIXED_SC needs -DSWG_FM=<match> -DSWG_FX=<mismatch> -DSWG_FO=<open> -DSWG_FE=<extend>"
#endif
#if (SWG_FO) > 0 || (SWG_FE) > 0 || (SWG_FO) + (SWG_FE) == 0
#error "SWG_FIXED_SC: open, extend must be <= 0 and open + extend < 0"
#endif
#define SWGF_OE ((SWG_FO) + (SWG_FE))
#define SWGF_A ((SWG_FM) > (SWG_FX) ? (SWG_FM) : (SWG_FX))
#define SWGF_VHI (SWGF_A - SWGF_OE)
#ifdef FAST_ADIFF_W
#error "SWG_FIXED_SC derives FAST_ADIFF_W from the scoring; do not set it"
#endif
// smallest signed width holding [oe, A - oe] (x, y in [oe, extend] lie inside)
#if SWGF_VHI <= 3 && SWGF_OE >= -4
#define FAST_ADIFF_W 3
#elif SWGF_VHI <= 7 && SWGF_OE >= -8
#define FAST_ADIFF_W 4
#elif SWGF_VHI <= 15 && SWGF_OE >= -16
#define FAST_ADIFF_W 5
#elif SWGF_VHI <= 31 && SWGF_OE >= -32
#define FAST_ADIFF_W 6
#else
#error "SWG_FIXED_SC: scoring range too wide"
#endif
constexpr int SwgfBits(long lo, long hi)  // smallest signed width holding [lo, hi]
{
    return (lo >= -(1L << 2) && hi < (1L << 2)) ? 3 : (lo >= -(1L << 3) && hi < (1L << 3)) ? 4 :
           (lo >= -(1L << 4) && hi < (1L << 4)) ? 5 : (lo >= -(1L << 5) && hi < (1L << 5)) ? 6 :
           (lo >= -(1L << 6) && hi < (1L << 6)) ? 7 : 8;
}
constexpr int SwgfMax(int a, int b) { return a > b ? a : b; }
constexpr int SwgfMin(int a, int b) { return a < b ? a : b; }
constexpr int SWGF_SLO_CLAMP = 2 * SWGF_OE - 1;                                       // ADiffS lower clamp
constexpr int SWGF_SM = SwgfMax(SWG_FM, SWGF_SLO_CLAMP);                              // clamped match
constexpr int SWGF_SX = SwgfMax(SWG_FX, SWGF_SLO_CLAMP);                              // clamped mismatch
constexpr int SWGF_SLO = SwgfMin(SWGF_SM, SWGF_SX);                                   // s_lo
constexpr int SWGF_Q = -(SWG_FO);                                                     // k_q (extend iff z - ci <= q)
#ifdef SWGF_MUT_W
// mutation test only: ci / cd / z / s' one bit short (the csim range guard must fire)
constexpr int ADIFF_SW = SwgfMax(SwgfBits(SWGF_SLO_CLAMP, SWGF_A), FAST_ADIFF_W) - 1;
#else
constexpr int ADIFF_SW = SwgfMax(SwgfBits(SWGF_SLO_CLAMP, SWGF_A), FAST_ADIFF_W);   // >= W (u/v casts to SW)
#endif
constexpr int ADIFF_DW = SwgfBits(0, SwgfMax(SWGF_A - 2 * SWGF_OE, SWGF_Q));
constexpr int ADIFF_FW = SwgfMax(SwgfBits(SwgfMin(SWGF_SLO_CLAMP, 2 * SWGF_OE + SWGF_Q), SWGF_A + SWGF_Q), ADIFF_SW);
typedef ap_int<FAST_ADIFF_W> adiff_t;  // u, v, x, y
typedef ap_int<ADIFF_SW> adiff_s_t;    // ci, cd, z, s
typedef ap_int<ADIFF_DW> adiff_w_t;    // z - ci
// The compiled scoring must satisfy the run-time admission rules (SWGDiffScoringFits) restated at the exact widths.
static_assert(SWGF_A > 0, "SWG_FIXED_SC: max(match, mismatch) must be > 0");
static_assert(SwgfMin(SWG_FM, SWG_FX) <= 0, "SWG_FIXED_SC: FAST_TCLAMP_NARROW form needs s_lo <= 0");
static_assert(SWGF_OE >= -(1 << (FAST_ADIFF_W - 1)) && SWGF_VHI <= (1 << (FAST_ADIFF_W - 1)) - 1, "u, v, x, y width");
#ifndef SWGF_MUT_W
static_assert(SWGF_SLO_CLAMP >= -(1 << (ADIFF_SW - 1)) && SWGF_A <= (1 << (ADIFF_SW - 1)) - 1, "ci, cd, z, s' width");
#endif
static_assert(SwgfMax(SWGF_A - 2 * SWGF_OE, SWGF_Q) <= (1 << (ADIFF_DW - 1)) - 1, "z - ci, k_q width");
static_assert(SwgfMin(SWGF_SLO_CLAMP, 2 * SWGF_OE + SWGF_Q) >= -(1 << (ADIFF_FW - 1)) &&
              SWGF_A + SWGF_Q <= (1 << (ADIFF_FW - 1)) - 1, "ci + k_q compare width");
// The s' take compare h < -s_next uses -s_next <= -s_lo (<= 1 - 2 oe); nh = -h then lies in [s_lo, 0] (fits SW).
inline bool SWGFixAdmit(int match, int mismatch, int open, int extend)
{
    return match == SWG_FM && mismatch == SWG_FX && open == SWG_FO && extend == SWG_FE;
}
#endif

#ifndef FAST_ADIFF_W
#define FAST_ADIFF_W 5  // 2/-3/-2/-1: [-3, 5]; 3/-1/-1/-1: [-2, 5]
#endif

#ifndef SWG_FIXED_SC
typedef ap_int<FAST_ADIFF_W> adiff_t;       // u, v, x, y
typedef ap_int<FAST_ADIFF_W + 1> adiff_s_t; // ci, cd, z, s
typedef ap_int<FAST_ADIFF_W + 2> adiff_w_t; // z - ci
#endif
#ifdef FAST_ADIFF_SHALLOW
#define ADIFF_ROW_BITS (2 * FAST_ADIFF_W + 2) // {flag, cd (W+1), u (W)}
#else
#define ADIFF_ROW_BITS (2 * FAST_ADIFF_W + 1)
#endif
typedef ap_uint<ADIFF_ROW_BITS> adiff_row_t; // {flag, y, u} of the strip's last row, one per column

// Admission check (host / testbench): integer penalties; open, extend <= 0; |extend| <= |open| (DP-HLS boundary
// quirk: the initial row/column step by extend, interior gaps by open); every range above fits the widths; and the
// stock kernel's NINF stays far below every reachable score (open always wins at the boundary).
inline bool ADiffScoringFits(int match, int mismatch, int open, int extend, int L)
{
    if (open > 0 || extend > 0) return false;
    const int e = -open, q = -extend, A = match > mismatch ? match : mismatch;
    if (q > e) return false;
    if (q + e == 0) return false;
    const int hi = (1 << (FAST_ADIFF_W - 1)) - 1, lo = -(1 << (FAST_ADIFF_W - 1));
    if (A + q + e > hi || -(q + e) < lo) return false;               // u, v, x, y
    if (A + q > 2 * hi + 1 || -2 * (q + e) - 1 < 2 * lo) return false; // ci, cd, z, clamped s (W+1 bits)
    if (A + 2 * (q + e) > 4 * hi + 3) return false;                  // z - ci (W+2 bits)
    if ((long)(L + 2) * (q + e) * 2 > 29000) return false;           // stock NINF (-30000) margin
    return true;
}

// s clamped to the representable range (lower clamp: never wins, see above).
inline adiff_s_t ADiffS(int s, int open, int extend)
{
#pragma HLS inline
    const int lo = 2 * (open + extend) - 1;
    if (s < lo) s = lo;
    return (adiff_s_t)s;
}

// One cell with a given substitution candidate s (global: s = ADiffS(match/mismatch); local: s' = max(s, t), the clamp
// candidate t = -H(i-1,j-1) folded in, see ADIFF_LOCAL below). vL, xL, fL: own registers (left cell); uU, yU, fU: from
// the PE above. k_op = per-step gap extension (global: open; local: extend), k_oe = open + extend, k_q = -(k_oe - k_op).
// Tie order and strictness exactly as GlobalAffine::PE::Compute / LocalAffine::PE::Compute.
inline void ADiffPES(const adiff_s_t s,
                     const adiff_t vL, const adiff_t xL, const bool fL,
                     const adiff_t uU, const adiff_t yU, const bool fU,
                     const adiff_s_t k_op, const adiff_s_t k_oe, const adiff_w_t k_q,
                     adiff_t &v_out, adiff_t &x_out, bool &fI_out,
                     adiff_t &u_out, adiff_t &y_out, bool &fD_out, tbp_t &tbp, adiff_s_t &z_out)
{
#pragma HLS inline
    const adiff_s_t ci = (adiff_s_t)vL + (adiff_s_t)xL;
    const adiff_s_t cd = (adiff_s_t)uU + (adiff_s_t)yU;
#ifdef FAST_MUT_TIE
    // mutation test only: UP wins an I/D tie (stock: LEFT)
    const bool to_up = (cd >= ci) && (cd >= s);
    const bool to_left = !to_up && (ci >= s);
#else
    const bool to_left = (ci >= cd) && (ci >= s);  // H == I  (stock: max == write_score[0] first)
    const bool to_up = !to_left && (cd >= s);       // H == D
#endif
    const adiff_s_t z = to_left ? ci : (to_up ? cd : s);
    z_out = z;
    v_out = (adiff_t)(z - (adiff_s_t)uU);
    u_out = (adiff_t)(z - (adiff_s_t)vL);
    const adiff_w_t di = (adiff_w_t)z - (adiff_w_t)ci;  // I(i,j) is di below H(i,j)
    const adiff_w_t dd = (adiff_w_t)z - (adiff_w_t)cd;
#ifdef FAST_MUT_STRICT
    // mutation test only: an open/extend tie opens (stock: Iopen > Iext strict, a tie extends)
    fI_out = di < k_q;
    fD_out = dd < k_q;
#else
    fI_out = di <= k_q;  // Iext >= Iopen for the next cell: extend
    fD_out = dd <= k_q;
#endif
    x_out = fI_out ? (adiff_t)((adiff_w_t)k_op - di) : (adiff_t)k_oe;
    y_out = fD_out ? (adiff_t)((adiff_w_t)k_op - dd) : (adiff_t)k_oe;
    const ap_uint<2> dir = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
    tbp = (tbp_t)dir | (fL ? TB_IMAT : (tbp_t)0) | (fU ? TB_DMAT : (tbp_t)0);
}

// [dphls_swg_clk] CLK_CELLF: ADiffPES with the two extend flags and the x / y values taken off the
// z -> (z - ci) -> compare chain. z = max(ci, cd, s) (the tie order only picks the direction), so with k_q >= 0
//   fI = (z - ci <= k_q) <=> (cd <= ci + k_q) && (s <= ci + k_q)       fD likewise with ci and cd swapped,
// two compares against ci + k_q that run in parallel with the direction compares; and
//   x' = fI ? k_op - (z - ci) : k_oe = fI ? (ci + k_op) - z : k_oe     (ci + k_op formed in parallel; one subtract
// after z instead of subtract + compare). Same values as ADiffPES for every valid cell (x', y' are the same integers
// mod 2^W); csim cross-checks against ADiffPES (src/align.cpp). CLK_CELLF_MUT (mutation test only): fI ignores s.
inline void ADiffPESf(const adiff_s_t s,
                      const adiff_t vL, const adiff_t xL, const bool fL,
                      const adiff_t uU, const adiff_t yU, const bool fU,
                      const adiff_s_t k_op, const adiff_s_t k_oe, const adiff_w_t k_q,
                      adiff_t &v_out, adiff_t &x_out, bool &fI_out,
                      adiff_t &u_out, adiff_t &y_out, bool &fD_out, tbp_t &tbp, adiff_s_t &z_out)
{
#pragma HLS inline
#ifdef SWG_FIXED_SC
    typedef ap_int<ADIFF_FW> adiff_f_t;
#else
    typedef ap_int<FAST_ADIFF_W + 3> adiff_f_t;
#endif
    const adiff_s_t ci = (adiff_s_t)vL + (adiff_s_t)xL;
    const adiff_s_t cd = (adiff_s_t)uU + (adiff_s_t)yU;
#ifdef FAST_MUT_TIE
    const bool to_up = (cd >= ci) && (cd >= s);
    const bool to_left = !to_up && (ci >= s);
#else
    const bool to_left = (ci >= cd) && (ci >= s);
    const bool to_up = !to_left && (cd >= s);
#endif
    const adiff_s_t z = to_left ? ci : (to_up ? cd : s);
    z_out = z;
    v_out = (adiff_t)(z - (adiff_s_t)uU);
    u_out = (adiff_t)(z - (adiff_s_t)vL);
    const bool kq_nn = k_q >= (adiff_w_t)0;  // (z - ci <= k_q) needs 0 <= k_q when z == ci
    const adiff_f_t ciq = (adiff_f_t)ci + (adiff_f_t)k_q;
    const adiff_f_t cdq = (adiff_f_t)cd + (adiff_f_t)k_q;
#ifdef FAST_MUT_STRICT
    const bool fI = kq_nn && (adiff_f_t)k_q > 0 && (adiff_f_t)cd < ciq && (adiff_f_t)s < ciq;
    const bool fD = kq_nn && (adiff_f_t)k_q > 0 && (adiff_f_t)ci < cdq && (adiff_f_t)s < cdq;
#elif defined(CLK_CELLF_MUT)
    const bool fI = kq_nn && (adiff_f_t)cd <= ciq;  // mutation test only: the diagonal term is dropped
    const bool fD = kq_nn && (adiff_f_t)ci <= cdq && (adiff_f_t)s <= cdq;
#else
    const bool fI = kq_nn && (adiff_f_t)cd <= ciq && (adiff_f_t)s <= ciq;
    const bool fD = kq_nn && (adiff_f_t)ci <= cdq && (adiff_f_t)s <= cdq;
#endif
    const adiff_s_t cik = ci + k_op;
    const adiff_s_t cdk = cd + k_op;
    fI_out = fI;
    fD_out = fD;
    x_out = fI ? (adiff_t)(cik - z) : (adiff_t)k_oe;
    y_out = fD ? (adiff_t)(cdk - z) : (adiff_t)k_oe;
    const ap_uint<2> dir = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
    tbp = (tbp_t)dir | (fL ? TB_IMAT : (tbp_t)0) | (fU ? TB_DMAT : (tbp_t)0);
}

// [dphls_swg_lean] FAST_ADIFF_SHALLOW: the same cell in the shallow compare/select form (notes/fatpe/fill_probe_aff.cpp
// DIFF = 2, FINDINGS2 Q1). The PE keeps the candidate ci = v + x itself (instead of x) and passes cd = u + y down
// (instead of y), so no add precedes the compares; every output is selected from terms computed in parallel with them:
//   z = sel(ci, cd, s); v' = sel(ci, cd, s) - uU; u' = sel(...) - vL;
//   I-extend flag of (i,j+1): fI = (z - ci <= k_q) = sel(0, cd - ci, s - ci) <= k_q    (LEFT: 0 <= k_q)
//   D-extend flag of (i+1,j): fD = (z - cd <= k_q) = sel(ci - cd, 0, s - cd) <= k_q    (UP:   0 <= k_q)
//   ci' = x' + v' = fI ? ci - uU + k_op : v' + k_oe      (x' = k_op - (z - ci) when extending, else k_oe)
//   cd' = y' + u' = fD ? cd - vL + k_op : u' + k_oe
// Exactly ADiffPES's values (same compares, same tie order, the same TIE / STRICT mutation hooks); ci', cd' are the sums
// the next cell would form (true values in [2 oe, A], W+1 bits; intermediate sums wrap harmlessly mod 2^(W+1)).
inline void ADiffPESh(const adiff_s_t s,
                      const adiff_t vL, const adiff_s_t ci, const bool fL,
                      const adiff_t uU, const adiff_s_t cd, const bool fU,
                      const adiff_s_t k_op, const adiff_s_t k_oe, const adiff_w_t k_q,
                      adiff_t &v_out, adiff_s_t &ci_out, bool &fI_out,
                      adiff_t &u_out, adiff_s_t &cd_out, bool &fD_out, tbp_t &tbp, adiff_s_t &z_out)
{
#pragma HLS inline
#ifdef FAST_MUT_TIE
    const bool to_up = (cd >= ci) && (cd >= s);
    const bool to_left = !to_up && (ci >= s);
#else
    const bool to_left = (ci >= cd) && (ci >= s);
    const bool to_up = !to_left && (cd >= s);
#endif
    // flag terms (true differences, W+2 bits)
    const adiff_w_t d_cd_ci = (adiff_w_t)cd - (adiff_w_t)ci;
    const adiff_w_t d_s_ci = (adiff_w_t)s - (adiff_w_t)ci;
    const adiff_w_t d_ci_cd = (adiff_w_t)ci - (adiff_w_t)cd;
    const adiff_w_t d_s_cd = (adiff_w_t)s - (adiff_w_t)cd;
#ifdef FAST_MUT_STRICT
    const bool fi_l = (adiff_w_t)0 < k_q, fi_u = d_cd_ci < k_q, fi_d = d_s_ci < k_q;
    const bool fd_l = d_ci_cd < k_q, fd_u = (adiff_w_t)0 < k_q, fd_d = d_s_cd < k_q;
#else
    const bool fi_l = (adiff_w_t)0 <= k_q, fi_u = d_cd_ci <= k_q, fi_d = d_s_ci <= k_q;
    const bool fd_l = d_ci_cd <= k_q, fd_u = (adiff_w_t)0 <= k_q, fd_d = d_s_cd <= k_q;
#endif
    // value terms (mod 2^(W+1))
    const adiff_s_t vu_c = ci - (adiff_s_t)uU, vu_d = cd - (adiff_s_t)uU, vu_s = s - (adiff_s_t)uU;
    const adiff_s_t uv_c = ci - (adiff_s_t)vL, uv_d = cd - (adiff_s_t)vL, uv_s = s - (adiff_s_t)vL;
    const adiff_s_t ie = vu_c + k_op;  // ci - uU + k_op
    const adiff_s_t de = uv_d + k_op;  // cd - vL + k_op
    const adiff_s_t io_c = vu_c + k_oe, io_d = vu_d + k_oe, io_s = vu_s + k_oe;  // v' + k_oe per source
    const adiff_s_t do_c = uv_c + k_oe, do_d = uv_d + k_oe, do_s = uv_s + k_oe;  // u' + k_oe per source
    const bool fI = to_left ? fi_l : (to_up ? fi_u : fi_d);
    const bool fD = to_left ? fd_l : (to_up ? fd_u : fd_d);
    const adiff_s_t z = to_left ? ci : (to_up ? cd : s);
    z_out = z;
    v_out = (adiff_t)(to_left ? vu_c : (to_up ? vu_d : vu_s));
    u_out = (adiff_t)(to_left ? uv_c : (to_up ? uv_d : uv_s));
    fI_out = fI;
    fD_out = fD;
    ci_out = fI ? ie : (to_left ? io_c : (to_up ? io_d : io_s));
    cd_out = fD ? de : (to_left ? do_c : (to_up ? do_d : do_s));
    const ap_uint<2> dir = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
    tbp = (tbp_t)dir | (fL ? TB_IMAT : (tbp_t)0) | (fU ? TB_DMAT : (tbp_t)0);
}

// Global affine cell (dphls_affine_diff interface, unchanged behaviour).
inline void ADiffPE(const char_t q, const char_t r,
                    const adiff_t vL, const adiff_t xL, const bool fL,
                    const adiff_t uU, const adiff_t yU, const bool fU,
                    const adiff_s_t s_match, const adiff_s_t s_mismatch,
                    const adiff_s_t k_op, const adiff_s_t k_oe, const adiff_w_t k_q,
                    adiff_t &v_out, adiff_t &x_out, bool &fI_out,
                    adiff_t &u_out, adiff_t &y_out, bool &fD_out, tbp_t &tbp)
{
#pragma HLS inline
    const adiff_s_t s = (q == r) ? s_match : s_mismatch;
    adiff_s_t z;
    ADiffPES(s, vL, xL, fL, uU, yU, fU, k_op, k_oe, k_q, v_out, x_out, fI_out, u_out, y_out, fD_out, tbp, z);
}

// ---------------------------------------------------------------------------------------------------------------
// ADIFF_LOCAL (kernels/local_affine/params.h): DP-HLS local_affine = Smith-Waterman-Gotoh (notes/swg_diff/NOTES.md).
//   Iopen = H(i,j-1) + open + extend, Iext = I(i,j-1) + extend (per-step extension = extend), H = max(I, D, M, 0),
//   pointer LEFT if H == I, else UP if H == D, else DIAG (a clamped cell reads DIAG). Boundaries H(-1,.) = H(.,-1) = 0.
// The cell is ADiffPES with k_op = extend, k_oe = open + extend, k_q = -open and s' = max(s, t), t = max(-D0, s_lo)
// (D0 = H(i-1,j-1), s_lo = smallest clamped s; exact since s >= s_lo). As built (src/align.cpp, v4): s' of the next
// cell is precomputed into a register (next reference char from a one-ahead shift register; D0 of the next cell =
// the PE above's D0 + z of one wavefront earlier, sent down unsummed), so the cell chain equals the global one.
// Absolute H(i,j) = D0 + z feeds the per-PE max tracker.
// Ranges (model notes/swg_diff/model_swgdiff.py): u, v in [oe, A - oe], x, y in [oe, extend], ci, cd in [2 oe, A],
//   z in [s_lo, A], z - ci in [0, A - 2 oe], t in [s_lo, 0]; D0, H in [0, L*A].
// [dphls_swg_lean3] ADIFF_HB: width of D0 / absolute H (default 16 = swg_lean2). Valid cells have H in [0, L*A], so
// HB = 14 admits L*A <= 8191 (L2048: match <= 3). Invalid cells may wrap (don't care, as before). The tracker's
// initial value is NINF at 16 bits and the most negative HB-bit value otherwise (mapped back to NINF at the output).
#ifndef ADIFF_HB
#define ADIFF_HB 16
#endif
typedef ap_int<ADIFF_HB> adiff_h_t;  // D0 and absolute H (local)
#if ADIFF_HB >= 16
#define ADIFF_TRK_INIT ((adiff_h_t)NINF)
#else
#define ADIFF_TRK_INIT ((adiff_h_t)(-(1L << (ADIFF_HB - 1))))
#endif
// [dphls_swg_lean, ported from dphls_swg_score] FAST_TRK_NARROW: the per-PE tracker keeps the wavefront index within
// the strip (< L + PE - 1) and the strip index (< L / PE) in narrow registers instead of two 32-bit idx_t (p_col =
// strip * (L + PE - 1) + the wavefront index, rebuilt once after the reduction): same values.
constexpr int AdiffClog2(long v) { return v <= 1 ? 0 : 1 + AdiffClog2((v + 1) / 2); }
#ifdef FAST_TRK_NARROW
typedef ap_uint<AdiffClog2((long)MAX_REFERENCE_LENGTH + PE_NUM)> adiff_trkc_t;
typedef ap_uint<AdiffClog2((long)(MAX_QUERY_LENGTH + PE_NUM - 1) / PE_NUM + 1)> adiff_trkk_t;
#else
typedef idx_t adiff_trkc_t;
typedef idx_t adiff_trkk_t;
#endif

// Admission (local): integer penalties, open, extend <= 0, the widths above, L*A < 2^15 (D0 / H 16 bit). No
// |extend| <= |open| condition (the local boundary is 0, no InitRow/InitCol quirk).
inline bool SWGDiffScoringFits(int match, int mismatch, int open, int extend, int L)
{
#ifdef SWG_FIXED_SC
    // fixed scoring: only the compiled scoring is admitted (its widths are checked by the static_asserts above)
#ifndef SWGF_MUT_NOREFUSE
    if (!SWGFixAdmit(match, mismatch, open, extend)) return false;
#endif
    {
        const int Af = match > mismatch ? match : mismatch;
#if ADIFF_HB >= 16
        return !(Af > 0 && (long)L * Af > 32000);
#else
        return !(Af > 0 && (long)L * Af > (1L << (ADIFF_HB - 1)) - 1);
#endif
    }
#endif
    if (open > 0 || extend > 0) return false;
    const int oe = open + extend, A = match > mismatch ? match : mismatch;
    if (oe == 0) return false;
    const int hi = (1 << (FAST_ADIFF_W - 1)) - 1, lo = -(1 << (FAST_ADIFF_W - 1));
    if (A - oe > hi || oe < lo) return false;                       // u, v, x, y
    if (A > 2 * hi + 1 || 2 * oe - 1 < 2 * lo) return false;        // ci, cd, z, s', t (W+1 bits)
    if (A - 2 * oe > 4 * hi + 3) return false;                      // z - ci (W+2 bits)
#if ADIFF_HB >= 16
    if (A > 0 && (long)L * A > 32000) return false;                 // D0 / H: ap_int<16>
#else
    if (A > 0 && (long)L * A > (1L << (ADIFF_HB - 1)) - 1) return false;  // D0 / H: ap_int<ADIFF_HB> (lean3)
#endif
#ifdef FAST_TCLAMP_NARROW
    if ((match < mismatch ? match : mismatch) > 0) return false;    // narrow clamp form assumes s_lo <= 0
#endif
    return true;
}

// r3 6-code relocation (lemma B) in local: the per-step extension is extend, so mismatch > 2 * extend.
inline bool SWGDiffRelocR3Fits(int match, int mismatch, int open, int extend)
{
    return open <= 0 && extend <= 0 && mismatch > 2 * extend;
}

#ifdef FAST_ADIFF_SHALLOW
inline adiff_row_t ADiffPackRowSh(const adiff_t u, const adiff_s_t cd, const bool f)
{
#pragma HLS inline
    adiff_row_t w;
    w.range(FAST_ADIFF_W - 1, 0) = u.range(FAST_ADIFF_W - 1, 0);
    w.range(2 * FAST_ADIFF_W, FAST_ADIFF_W) = cd.range(FAST_ADIFF_W, 0);
    w[2 * FAST_ADIFF_W + 1] = f;
    return w;
}
#endif

inline adiff_row_t ADiffPackRow(const adiff_t u, const adiff_t y, const bool f)
{
#pragma HLS inline
    adiff_row_t w;
    w.range(FAST_ADIFF_W - 1, 0) = u.range(FAST_ADIFF_W - 1, 0);
    w.range(2 * FAST_ADIFF_W - 1, FAST_ADIFF_W) = y.range(FAST_ADIFF_W - 1, 0);
    w[2 * FAST_ADIFF_W] = f;
    return w;
}

#endif
