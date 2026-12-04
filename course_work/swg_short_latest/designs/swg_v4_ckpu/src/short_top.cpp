// swg_v3_cs (designs/swg_v3_cs/NOTES.md): swg_v3_cell with the fill C-slowed 2 ways (two pair streams per engine,
// cell in 2 stages; see the fill section). swg_v3_cell (designs/swg_v3_cell/NOTES.md): swg_v3_flat with the cell replaced by the ADiffPES form of
// swg_short3cs_a (I / D offsets x = I - H_left, y = D - H_up, flags fI / fD; clamp folded into s' = max(s, -Hd)
// precomputed one column ahead from the PE above's registered H), so the own-state loop is add -> compare -> select.
// dphls_swg_v2 (notes/swg_v2/NOTES.md): SWG-short rebuilt on the SW-short structure. Copy of dphls_swg_short3cs_a with
// the fill replaced (single stream, no C-slow; own absolute H per PE updated H += U; 5-bit V / U, 3-bit saturated
// a = H - I / b = H - D; clamp decided on hin < 16; column-carry max cell + bottom tracker; no per-PE tracker / shadows /
// scanner / column chain / scoring chain). Walker, Gather, AxiW, store layout (2 sets x 4 slots), host and output
// format unchanged. Lq reaches the query staging through LoaderR -> lqs -> LoaderQ -> qls (row-valid bits).
// ---- dphls_swg_short3cs_a header:
// dphls_swg_short (notes/swg_short/NOTES.md): SWG-short = DP-HLS local affine (Smith-Waterman-Gotoh, tools/swg_ref.py
// semantics) on the query-resident back-to-back engine of dphls_short2 (narrow registered fill control, Gather + AxiW
// writer). Same top signature as dphls_short2 (FAST_IO + FAST_KB + FAST_TBOUT=3) with the 5-field local-affine
// Penalties (kernels/local_affine/params.h).
//
// One CU = N_BLOCKS engines. Engine b aligns pair (kb, b) of every batch kb of the call, back to back:
//  Fill<b>  PE_NUM (= MAX_QUERY_LENGTH) query-resident affine difference PEs (cell = notes/swg_short/fill_swg.cpp =
//           affdiff.h ADiffPES plain form with s' = max(s, max(-D0, s_lo)) precomputed one column ahead; D0 = the PE
//           above's registered D0 + z; absolute H 11 bit). The reference streams one column per cycle; pairs occupy fixed
//           SL-column slots (columns >= Lr invalid), token on column 0 (left state v 0 / x oe / f 0, D0 0, query switch,
//           tracker restart), end-of-slot (eop) on column SL - 1 (loads the per-PE shadow (max H, column)). A 256:1
//           scanner (strict '>', PE 0 first, rows < Lq) runs 256 iterations after PE 0's eop and issues the walker job
//           {i*, j*, slot} (= oracle tie rule min (i, j) at PE >= L). zr / d0r update only on valid cells, so a column
//           bubble (reference word late) between two valid columns keeps D0 / H right. Pointers 4 b (bits[1:0] H source
//           1 left / 2 diag / 3 up, bit 2 I-extend, bit 3 D-extend), deskewed per 32-row group, written column-addressed
//           into 2 sets x NBK banks x 2 slots x SL words of 128 b. The fill loop serves both walkers' column reads.
//  Walk<b,s> windowed local-affine walker (notes/swg_short/walker_swg.cpp v2 logic in the short2 FSM): start at the max
//           cell, StateInit from bits[1:0], MM / INS / DEL non-reloc, stop after the code at i == 0 or j == 0 (the
//           terminating 0 is the Gather's zero padding); 4-bit codes, 16 per 64-bit word; epoch carried across calls.
//  Loader / Gather / AxiW: as dphls_short2; tb_i / tb_j = the max cell (carried in the walker's last record).
// Scoring: run-time (penalties[0] of the call); admission (include/swgshort.h) in the testbench and the host.
// csim: the top steps every engine process one iteration at a time (round robin, optional jitter, SHORT_SLOWWALK,
// SHORT_BUBBLE = random column bubbles mid-pair); FIFOs persist across calls; SHORT_FIFO_LEFTOVER / SWG_STORE_LATE checks.
// swg_v4_ck (notes/swg_v4clk/NOTES.md): swg_v4_qr + a chip-clock bundle aimed at the routed v4_qr chip's failing classes
// (145360: WNS -0.881 @ 300 MHz, 39,760 failing endpoints, flat wall from -0.72 to -0.88):
//  CK credit + RLAT2 (default on): words-FIFO credits (the fill issues a store column read only with a credit, the walker
//     returns one per packet consumed), so the read -> bank mux -> FIFO write is feed-forward and the FIFO's full_n no
//     longer steps the column counter / store read address (chip class B, -0.881); the store BRAM read then uses the
//     BRAM output register (latency 2, FillLoop depth 3), so BRAM clock-to-out no longer sits in front of the bank mux
//     and the words-FIFO LUTRAM (chip class A, 105 of the 200 worst endpoints, -0.863).
//  CK_NO_PWS off: store write enable per (bank, set) register instead of the shared set-select register st_pws (OOC
//     worst path, st_pws -> 64 store BRAM ENARDEN).
//  CK_NO_BT off: bottom tracker fed through 2 registers (one ring turn) instead of straight from the carry DSP's P
//     (chip class C, DSP P -> add -> compare -> j_bi, -0.865); its job is issued 2 cycles later.
//  CK_NO_TOK off: the q_next copy of PEs >= 2 is enabled by st.tk1[0] (the token, 2 cycles = one stream turn later,
//     a register) instead of in_tok (chip class E: in_tok replicas fanout ~760 -> qn regs, -0.771).
//  CK_FRP (off): FillLoop / WalkLoop pipeline style=frp (no pipeline-enable fan-out; probe).
// swg_v4_ckp (notes/swg_v4clk): swg_v4_ck with the store read at latency 1 (CK_RLAT1: the latency-2 read cost +2.1k
// LUT / engine) and the selected packet registered (CK_PKREG): read + bank mux -> st.pk this cycle, st.pk -> words FIFO
// next cycle. Credits make the delayed write feed-forward (the credit is taken at the read).
// swg_v4_ckpu (notes/swg_v4clk task 3): swg_v4_cku (pointer store in URAM, read on the URAM output register, latency 2,
// FillLoop latency bound 3) + the ckp registered packet (CK_PKREG) on the URAM read branch: read + bank mux -> st.pk,
// st.pk -> words FIFO next cycle (credit taken at the read). CK_RLAT1 is not used: a URAM read has latency 2.
// For a second kernel in one xclbin compile with -Dseq_align_multiple_static=<other name> and v++ -k <other name>.
#ifndef CK_URAM
#define CK_URAM
#endif
#ifndef CK_PKREG
#define CK_PKREG
#endif
#include <hls_stream.h>
#ifdef __SYNTHESIS__
#include <hls_task.h>
#endif
#include "params.h"
#include "seq_align_multiple.h"
#ifndef __SYNTHESIS__
#include <cstdio>
#include <cstdlib>
#include <vector>
#endif

#if !defined(FAST_IO) || !defined(FAST_KB) || FAST_TBOUT != 3
#error "dphls_swg_short needs FAST_IO, FAST_KB and FAST_TBOUT=3"
#endif
#ifndef MUT
#define MUT 0
#endif
#define SPE PE_NUM
#define SL MAX_REFERENCE_LENGTH
#define SG 32
#define SNBK (SPE / SG)
static_assert(SPE == MAX_QUERY_LENGTH, "dphls_swg_short: PE_NUM must equal MAX_QUERY_LENGTH (query resident)");
static_assert(SPE % SG == 0 && SNBK <= 16, "dphls_swg_short: PE_NUM must be a multiple of 32, <= 512");
static_assert(SL == 256 || SL == 128 || SL == 512, "dphls_swg_short: SL must be a power of two (slot addressing)");
static_assert(SL % 64 == 0 && SPE % 64 == 0, "dphls_swg_short: 64-base words");
#define SL_LOG (SL == 128 ? 7 : SL == 256 ? 8 : 9)
#define PE_LOG (SPE == 128 ? 7 : SPE == 256 ? 8 : SPE == 512 ? 9 : SPE <= 64 ? 6 : 9)
#define RPB FAST_TB_ROWS_PER_BEAT
#define CPW 16                                              // path codes (4 b) per 64-bit word
#define PW ((MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) / CPW) // path words kept per pair (= 2L codes, the oracle cap)
#define WPB (RPB >= CPW ? RPB / CPW : 1)                    // path words per output beat

#ifdef SWG_FIXED_SC
#if !defined(SWG_FM) || !defined(SWG_FX) || !defined(SWG_FO) || !defined(SWG_FE)
#error "SWG_FIXED_SC needs -DSWG_FM=<match> -DSWG_FX=<mismatch> -DSWG_FO=<open> -DSWG_FE=<extend>"
#endif
#endif
#ifndef SWGV2_VW
#define SWGV2_VW 5   // V, U: [open + extend, max(match, mismatch) - (open + extend)]
#endif
#ifndef SWGV2_ABW
#define SWGV2_ABW 3  // a, b saturated at -open + 1
#endif
#define SWGV2_HB 11
#ifndef SWGV3_FILL_LAT
#ifdef CK_RLAT1
#define SWGV3_FILL_LAT 2 // FillLoop iteration latency bound (the BRAM read for the walker needs 2)
#else
#define SWGV3_FILL_LAT 3 // swg_v4_ck: store read with the BRAM output register (latency 2) -> FIFO write one stage later
#endif
#endif  // absolute H (unsigned): L * max(match, mismatch) < 2048
typedef ap_int<SWGV2_VW> vd_t;
typedef ap_uint<SWGV2_ABW> ab_t;
typedef ap_int<8> cw_t;         // cell arithmetic
typedef ap_uint<SWGV2_HB> h_t;
typedef ap_uint<4 * SG> bw_t;  // one bank word: 32 rows x 4 b
typedef ap_uint<8 * SG> win_t; // banks g (high) and g-1 (low)
typedef ap_uint<3> ep_t;
typedef ap_uint<128> sw_t; // 64 bases
typedef ap_uint<10> ln_t;
typedef ap_uint<SL_LOG> colj_t;
typedef ap_uint<PE_LOG> rowi_t;
struct sreq_t { ap_uint<4> g; ap_int<11> c; ap_uint<2> slot; ep_t ep; };
struct spkt_t { win_t w; ep_t ep; };
struct sjob_t { rowi_t bi; colj_t bj; ap_uint<2> slot; bool dr; }; // dr: the fill's sticky drop flag (see FillIter)
struct sout_t { ap_uint<64> d; ln_t len; bool last; rowi_t bi; colj_t bj; bool dr; };
struct smeta_t { ln_t lq, lr; };
// run-time scoring: match / mismatch (clamped at 2 (open + extend) - 1, below every I / D candidate), open + extend,
// extend (per-step extension), -open (open iff a > -open), -open + 1 (a / b saturation and NINF boundary)
typedef ap_int<SWGV2_VW + 1> c6_t; // ci / cd / s' / z: [2 (open + extend) - 1, max(match, mismatch)]
typedef ap_int<SWGV2_VW + 2> c7_t; // z - ci, z - cd
// swg_v4_narrow (PLAN_1TCUPS lever 1): fixed scoring only. Every cell field is stored as an unsigned offset from its
// compile-time minimum, so the constant offsets cancel in every compare / difference:
//   vS = V - oe, uS = U - oe in [0, VSMAX = smax - 2 oe];  tx = x - oe, ty = y - oe in [0, Q = -open];
//   ci'' = vS + tx, cd'' = uS + ty, z'' = z - 2 oe, s'' = max(s' - 2 oe, 0) in [0, CMAX = VSMAX + Q] (s'' < 0 never
//   wins: ci'', cd'' >= 0, and the compares are >=); di = z'' - ci'', dd = z'' - cd'' unchanged.
//   v' = z'' - uS, u' = z'' - vS (as offsets), x' = fI ? Q - di : 0; H = (H_left - vS) + z'' + oe.
#ifndef SWG_FIXED_SC
#error "swg_v4_narrow needs SWG_FIXED_SC (field widths are derived from the compile-time scoring)"
#endif
static constexpr int nbits_u(int v) { return v < 2 ? 1 : 1 + nbits_u(v >> 1); }
#define SC_OE (SWG_FO + SWG_FE)
#define SC_Q (-(SWG_FO))
#define SC_SMX ((SWG_FM > SWG_FX ? SWG_FM : SWG_FX) > 0 ? (SWG_FM > SWG_FX ? SWG_FM : SWG_FX) : 0)
#define SC_VSMAX (SC_SMX - 2 * SC_OE)
#define SC_CMAX (SC_VSMAX + SC_Q)
typedef ap_uint<nbits_u(SC_VSMAX)> vs_t; // V - oe, U - oe, s''
typedef ap_uint<nbits_u(SC_Q)> tx_t;     // x - oe, y - oe
typedef ap_uint<nbits_u(SC_CMAX)> cz_t;  // ci'', cd'', z'', di, dd
// swg_v4_dsph: the column carry (hacc hs = ha + V and the relative max e' = e - V of swg_v4_ec) of two rows in ONE
// 48-bit add bound to a DSP48E2 ALU, whose result is the m2 state itself (no logic between the add and the registers,
// so Vivado can use the DSP P register). Both lanes of a row add the same V (sign-extended), so one add serves them:
//   H lane: ha1 + V (K bits, mod 2^K; carry into a zero guard bit)  -> hacc of m2 (H(m, j) mod 2^K, exact: H < 2^K)
//   D lane: f1 + V  (f = ~e on K bits, V on K + 1 bits; carry into a zero guard bit) -> raw r: r[K] = (d = e1 - V < 0),
//           r[K-1:0] = ~d mod 2^K. The take (rvH && r[K]) and e2 = take ? 0 : d are applied one cycle later, at the
//           m2 -> m1 shift (f of m1 = take ? ~0 : r[K-1:0]); the row index likewise.
// Exactness: valid rows have e1 in [0, Hmax], V in [oe, smax], so f1 + V >= 0 and r[K] is the true sign of -d - 1 + 2^K
// when 2^K > Hmax - oe; rows >= Lq wrap mod 2^K (e + hacc = cm mod 2^K; cm <= Hmax < 2^K is rebuilt exactly).
// Lanes: [H_a: K+1][D_a: K+2][H_b: K+1][D_b: K+1 (+ carry)] -> 4K + 6 <= 48 bits.
static constexpr int DK_C = nbits_u(SPE * SC_SMX - SC_OE); // constant (HLS: no recursive call at run time)
#define DK DK_C
static_assert(4 * DK + 6 <= 48, "swg_v4_dsph: carry lanes do not fit one DSP48E2 for two rows");
typedef ap_uint<DK> hk_t;     // hacc mod 2^K, f = ~e
typedef ap_uint<DK + 1> hr_t; // raw D lane
typedef ap_uint<48> dp_t;
#define DO_DA (DK + 1)
#define DO_HB (2 * DK + 3)
#define DO_DB (3 * DK + 4)
static inline ap_int<DK + 1> DspV(vs_t v)
{
#pragma HLS inline
    return (ap_int<DK + 1>)((int)v + SC_OE); // V = vS + oe
}
static inline hk_t DspHs(vs_t v) // row 0: hacc = V (row -1 H = 0)
{
#pragma HLS inline
    return (hk_t)DspV(v);
}
#if MUT == 20
static inline bool DspTake(hr_t r, bool tv) { return tv && (r[DK] || r.range(DK - 1, 0) == (hk_t)-1); } // MUT20: d <= 0
#elif MUT == 21
static inline bool DspTake(hr_t r, bool tv) { return r[DK]; }                                          // MUT21: no row mask
#else
static inline bool DspTake(hr_t r, bool tv) { return tv && r[DK]; }
#endif
#ifndef __SYNTHESIS__
#define SWG_RANGE(v, lo, hi) do { const int v_ = (int)(v); if (v_ < (lo) || v_ > (hi)) { \
    fprintf(stderr, "SWG_RANGE %s=%d not in [%d, %d]\n", #v, v_, (int)(lo), (int)(hi)); abort(); } } while (0)
#else
#define SWG_RANGE(v, lo, hi) do { } while (0)
#endif
// sm0 / sx0 = max(match, 0) / max(mismatch, 0): s' where Hd = 0 (row 0, column 0); q = -open (extend iff z - ci <= q)
struct sc_t { cw_t sm, sx, sm0, sx0, oe, e, q; };

// ------------------------------------------------------------------------------------------------------ fill
// swg_v3_cs: the swg_v3_cell fill C-slowed 2 ways (the swg_short3cs_a scheme: cell split in 2 stages, 2 chain
// registers per PE), with swg_v3's column-carry max cell + bottom tracker instead of swg_short3cs_a's per-PE tracker
// rings / shadows / 256:1 scanner. Two pair streams per engine, interleaved by cycle parity: ph = stream whose column is
// generated, precomputed and in stage 1 this cycle; stage 2 / store run stream 1 - ph. Stream s = pair parity within the
// call = pointer-store set s = walker s = loader FIFOs [s] (as swg_v3_cell's sets), so walkers / Gather are unchanged.
// Per-stream control sits in a 2-deep ring (cs0 = stream ph, cs1 = 1 - ph) rotated every cycle.
// Column chain: input reg -> m1[0] -> m2[0] -> m1[1] -> ... -> m2[SPE-1] -> m1[SPE] (m1 = stream ph, m2 = 1 - ph).
// Cell regs H / v / x / fI alternate streams (H holds stream ph at the cycle start, Hp stream 1 - ph).
// Column carry: the column in m1[m + 1] meets its row-m cell in H[m] (committed by the stage 2 it just left):
// cm2[m + 1] = max(cm1[m + 1], H[m]) (strict, rows < Lq), then cm1[m + 2] = cm2[m + 1]; cm2[SPE] feeds the stream's
// (swg_v4_ec: stored as ce = cm - hacc, cm2[SPE] = ce2[SPE] + ha2[SPE] rebuilt at the bottom tracker)
// bottom tracker one cycle later (stream 1 - ph then), which issues the walker job on the pair's eop column.
// Job slot = the stream's job counter (pairs of a stream use slots 0, 1, 2, 3, 0, ... in order, credit <= 3).
#define NSLOT 4
#define SDEPTH (NSLOT * SL)
typedef ap_uint<24> cnt_t;   // pairs per engine per call (n_kb)
struct scmd_t { cnt_t n; sc_t k; }; // per-call command to the free-running fill (LoaderR, one per engine per call)
typedef ap_uint<SL_LOG + 1> col_t;
typedef ap_uint<8 * SG> dly_t;      // per-row deskew line, 4 b per cycle, up to 62 cycles
typedef ap_uint<2> slot_t;
typedef ap_uint<3> qv_t;            // query base (bits 1:0) + row valid (bit 2: row < Lq)

// per-stream control (ring element)
struct FCs
{
    cnt_t n, ninj;           // pairs of this stream in the call, injected
    bool more;               // ninj < n
    col_t col;               // column of the current pair, SL = between pairs
    ln_t lr;
    bool have_meta;
    smeta_t m;
    sw_t rw, qw;
    ap_uint<7> qleft;
    ap_uint<10> qcnt;
    bool qfull, hq;
    ln_t qlq;
    bool psh, pfin;          // registered staging shift of the previous turn (v4_qr): apply, then qfull = pfin
    qv_t pbase;
    ap_uint<3> ic;           // injected pairs mod 8 (credit vs dc)
    h_t bb;                  // bottom tracker: best, its row / column, column counter
    rowi_t bi;
    colj_t bj, bc;
    slot_t jslot;            // slot of this stream's next job
};

struct FillSt
{
    cnt_t n, ndone;
    bool alive;
    sc_t k;
    ap_uint<1> ph;
    FCs cs0, cs1;
    ap_uint<3> dc[2];        // done pairs per stream mod 8
    bool jpend[2];           // pending walker job per stream (retried, lossless)
    sjob_t jpk[2];
    bool drop;               // sticky: some jobs write_nb failed (never expected; tb_i bit 15 to the host)
    sreq_t rs[2];
    bool rpi, tki, epi;
    char_t ri;
    bool rp1[SPE + 1], tk1[SPE + 1], ep1[SPE + 1];
    char_t r1[SPE + 1];
    bool rp2[SPE], tk2[SPE], ep2[SPE];
    char_t r2[SPE];
    qv_t qa[SPE], qb[SPE], qn0[SPE], qn1[SPE], qc0[SPE], qc1[SPE]; // staging chain (ph / 1-ph), q_next / q_cur rings
    vs_t sS[SPE], sp1[SPE];
    bool rvS[SPE], rv1[SPE], rvm[SPE], rvH[SPE];                  // row valid, travelling with s' -> stage 1 -> H
    cz_t zm[SPE], cim[SPE], cdm[SPE];
    vs_t vLm[SPE], uUm[SPE];
    tx_t xLm[SPE];
    bool fLm[SPE], fUm[SPE];
    ap_uint<2> dirm[SPE];
    vs_t v[SPE], ub[SPE];
    tx_t x[SPE], yb[SPE];
    bool fI[SPE], fb[SPE];
    hk_t ce1[SPE + 1];              // swg_v4_dsph: f = ~(cm - hacc) of the column in m1[m]
    hr_t ce2[SPE + 1];              // raw D lane of the column in m2[m] (take / gating applied at the shift)
    bool tv2[SPE + 1];              // row valid of that raw lane (rvH of row m - 1)
    hk_t ha1[SPE + 1], ha2[SPE + 1]; // hacc = H(m - 1, j) mod 2^K of the column in m1[m] / m2[m] (swg_v3_hacc)
    rowi_t ci1[SPE + 1], ci2[SPE + 1];
    bool brp, btk, bep;      // flags of the column whose final carry is in ce2[SPE]
    dly_t dly[SPE];
    ap_uint<SL_LOG> gc0[SNBK], gc1[SNBK];
    slot_t gp0[SNBK], gp1[SNBK];
    // swg_v4_fo: per-bank store register stage (written to the BRAM one cycle later), so the shared stream-phase /
    // pipeline control no longer fans out straight to all 64 store BRAMs (v4_nh NB4 worst paths, 93 % route)
    bool pwv[SNBK];
    ap_uint<1> pws[SNBK];
    bool pwv0[SNBK], pwv1[SNBK]; // swg_v4_ck: write enable per (bank, set), so no shared set-select register fans out
    // swg_v4_ck: words-FIFO credits per walker: 8 (the FIFO depth) minus packets sent and not yet consumed. A column
    // read is issued only with a credit, so the FIFO write cannot fail. Never reset by a call: stale packets left in a
    // FIFO are consumed (and credited) by the walker in a later call.
    ap_uint<4> cr[2];
    spkt_t pk[2];  // swg_v4_ckp: registered packet per walker (written to its words FIFO the cycle after the read)
    bool pkv[2];
    // swg_v4_ck: bottom tracker input, 2 registers (one ring turn): cm, row, take flag inputs and column flags
    h_t bt_c[2];
    rowi_t bt_r[2];
    bool bt_rp[2], bt_tk[2], bt_ep[2];
    ap_uint<SL_LOG + 2> pwa[SNBK];
    bw_t pww[SNBK];
#ifndef __SYNTHESIS__
    bool pwt[SNBK];          // csim: the pending word is its pair's first (token) column
    int pwp[SNBK];           // csim: its slot
#endif
};

#ifndef __SYNTHESIS__
template <int B>
static void FillPoison(FillSt &st);
#endif

template <int B>
static bool FillIter(FillSt &st, hls::stream<scmd_t> &cmd, hls::stream<sw_t> (&qws)[2], hls::stream<ln_t> (&qls)[2],
                     hls::stream<sw_t> (&rws)[2], hls::stream<smeta_t> (&metas)[2], hls::stream<sreq_t> (&req)[2],
                     hls::stream<spkt_t> (&words)[2], hls::stream<bool> (&crd)[2], hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
#pragma HLS inline
#ifdef CK_URAM
    // swg_v4_cku: both pointer-store sets of a bank in one URAM-backed array, address {set, slot, column}; 128 b x 2,048
    // = one 2-port URAM288 pair per bank (16 URAM / engine, 0 store RAMB36). 1 write (store) + 1 read (walker, set
    // s2 = the set the store is not writing this cycle) per cycle; read on the URAM output register (latency 2).
    static bw_t mem[SNBK][2 * SDEPTH];
#pragma HLS array_partition variable = mem type = complete dim = 1
#pragma HLS bind_storage variable = mem type = ram_s2p impl = uram latency = 2
#else
    static bw_t mem[2][SNBK][SDEPTH];
#pragma HLS array_partition variable = mem type = complete dim = 1
#pragma HLS array_partition variable = mem type = complete dim = 2
#endif
#if defined(CK_URAM)
#elif defined(CK_RLAT1)
#pragma HLS bind_storage variable = mem type = ram_s2p impl = bram
#else
#pragma HLS bind_storage variable = mem type = ram_s2p impl = bram latency = 2
#endif
#pragma HLS dependence variable = mem type = inter false
#pragma HLS dependence variable = mem type = intra false
#ifndef __SYNTHESIS__
    static int wc[2][NSLOT];  // csim store-completeness: valid words stored per (stream, slot) since the pair's token
    static int elr[2][NSLOT]; // csim: Lr of the pair in (stream, slot), latched at its eop column
    static long jn[2];        // csim: jobs issued per stream in the call
#endif
#ifdef SWG_FIXED_SC
    // swg_v4_fix: compile-time scoring (one bitstream per scoring). Same derivation as the kernel top, from
    // SWG_FM / SWG_FX / SWG_FO / SWG_FE; every k.* below is a constant, so the per-PE compares / adds fold.
    sc_t k;
    {
        const int oe = SWG_FO + SWG_FE, slo = 2 * oe - 1;
        k.sm = (cw_t)(SWG_FM < slo ? slo : SWG_FM);
        k.sx = (cw_t)(SWG_FX < slo ? slo : SWG_FX);
        k.oe = (cw_t)oe;
        k.e = (cw_t)SWG_FE;
        k.sm0 = k.sm > 0 ? k.sm : (cw_t)0;
        k.sx0 = k.sx > 0 ? k.sx : (cw_t)0;
        k.q = (cw_t)(-SWG_FO);
    }
#else
    const sc_t &k = st.k;
#endif
    const ap_uint<1> ph = st.ph;
    const ap_uint<1> s2 = ~ph;
    FCs a = st.cs0; // stream ph
    FCs b = st.cs1; // stream 1 - ph

    // ---- walker credits and read requests; call arm while idle
    ap_uint<2> nd = 0;
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        bool d;
        if (done[s].read_nb(d)) { st.dc[s]++; nd++; }
        sreq_t r;
        if (req[s].read_nb(r)) st.rs[s] = r;
    }
    {
        const cnt_t ndn = st.ndone + nd;
        st.ndone = ndn;
        bool alive_n = ndn < st.n;
        scmd_t c;
        if (!st.alive && cmd.read_nb(c))
        {
#ifndef __SYNTHESIS__
            FillPoison<B>(st);
            for (int s = 0; s < 2; s++) { jn[s] = 0; for (int t = 0; t < NSLOT; t++) { wc[s][t] = 0; elr[s][t] = -1; } }
#endif
            // idle: both streams drained (every pair done), only invalid columns in the array, staging stopped
            const cnt_t n0 = (c.n + 1) >> 1, n1 = c.n >> 1; // stream 0 = even pairs
            st.n = c.n; st.k = c.k; st.ndone = 0; alive_n = c.n > 0;
            a.n = ph ? n1 : n0; b.n = ph ? n0 : n1;
            a.ninj = 0; b.ninj = 0; a.more = a.n > 0; b.more = b.n > 0; a.ic = 0; b.ic = 0;
            a.jslot = 0; b.jslot = 0;
            a.qcnt = 0; b.qcnt = 0; a.qleft = 0; b.qleft = 0; a.qfull = false; b.qfull = false; a.hq = false; b.hq = false;
            a.psh = false; b.psh = false; a.pfin = false; b.pfin = false;
            st.dc[0] = 0; st.dc[1] = 0;
            for (int s = 0; s < 2; s++) st.rs[s].c = -1;
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                st.gp0[g] = 3; st.gp1[g] = 3; // first token -> slot 0
            }
        }
        st.alive = alive_n;
    }

    // ---- pending walker jobs (write_nb, retried; a failure sets the sticky drop flag)
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        if (st.jpend[s])
        {
            sjob_t j = st.jpk[s];
            j.dr = st.drop;
            bool ok;
#ifndef __SYNTHESIS__
            static bool mfail[2] = {true, true};
            const bool inj = (MUT == 12) && mfail[s];
            mfail[s] = !mfail[s];
            if (inj) ok = false;
            else ok = jobs[s].size() < 4 && jobs[s].write_nb(j); // hardware depth 4
#else
            ok = jobs[s].write_nb(j);
#endif
            if (ok) st.jpend[s] = false;
            else st.drop = true;
        }
    }

    // ---- column source, stream ph (ring element a)
    bool in_vld = false, in_tok = false, in_eop = false;
    char_t in_r = 0;
    if (!a.have_meta && a.more)
    {
        smeta_t m;
        const bool gm = ph ? metas[1].read_nb(m) : metas[0].read_nb(m);
        if (gm) { a.m = m; a.have_meta = true; }
    }
    const ap_uint<3> outst = (ap_uint<3>)(a.ic - st.dc[ph]);
#if MUT == 4
    const bool credit = outst <= NSLOT;     // MUT4: credit one pair short (slot overrun)
#else
    const bool credit = outst <= NSLOT - 1;
#endif
    if (a.col[SL_LOG])
    {
        if (a.have_meta && a.qfull && credit)
        {
            sw_t w;
            const bool gr = ph ? rws[1].read_nb(w) : rws[0].read_nb(w);
            if (gr)
            {
                a.rw = w; a.lr = a.m.lr; a.have_meta = false;
                in_tok = true; in_vld = true; in_r = (char_t)w.range(1, 0);
                a.col = 1; a.ic++;
                a.more = (a.ninj + 1) < a.n;
                a.ninj++;
            }
        }
    }
    else
    {
        bool ok = true;
#ifndef __SYNTHESIS__
        static const bool bub = getenv("SHORT_BUBBLE") != 0;
        static unsigned blcg = 777u + B;
        if (bub)
        {
            blcg = blcg * 1103515245u + 12345u;
            if (((blcg >> 16) % 5) == 0) ok = false; // csim: a column bubble of stream ph
        }
#endif
        if (ok && a.col.range(5, 0) == 0)
        {
            sw_t w;
            ok = ph ? rws[1].read_nb(w) : rws[0].read_nb(w);
            if (ok) a.rw = w;
        }
        if (ok)
        {
            const ap_uint<6> o = a.col.range(5, 0);
            in_r = (char_t)a.rw.range(2 * o + 1, 2 * o);
            in_vld = a.col < a.lr;
            in_eop = (a.col == SL - 1);
            a.col++;
#ifndef __SYNTHESIS__
            if (in_eop) elr[ph][(int)((a.ninj - 1) & (NSLOT - 1))] = a.lr;
#endif
        }
    }

    // ---- bottom tracker, stream 1 - ph (ring element b): final carry of the column that left m1[SPE] last cycle;
    //      min row, then min column on ties; the eop column issues the walker job
    {
        const bool btake = (SPE == 1) || DspTake(st.ce2[SPE], st.tv2[SPE]); // swg_v4_dsph: row SPE - 1's raw lane
        const hk_t be = btake ? (hk_t)0 : (hk_t)~st.ce2[SPE].range(DK - 1, 0); // e = cm - hacc
        const h_t c0 = (h_t)(hk_t)(be + st.ha2[SPE]);                         // cm (exact, < 2^K)
        const rowi_t r0 = btake ? (rowi_t)(SPE - 1) : st.ci2[SPE];
#ifdef CK_NO_BT
        const h_t c = c0; const rowi_t r = r0;
        const bool brp = st.brp, tkp = st.btk, bep = st.bep;
#else
        // swg_v4_ck: this cycle's column (stream 1 - ph) enters a 2-register line; the tracker works on the column that
        // entered 2 cycles ago, which belongs to the same stream (1 - ph), so it still updates ring element b.
#if MUT == 23
        const h_t c = st.bt_c[0]; const rowi_t r = st.bt_r[0];        // MUT23: one register only (the other stream's column)
        const bool brp = st.bt_rp[0], tkp = st.bt_tk[0], bep = st.bt_ep[0];
#else
        const h_t c = st.bt_c[1]; const rowi_t r = st.bt_r[1];
        const bool brp = st.bt_rp[1], tkp = st.bt_tk[1], bep = st.bt_ep[1];
#endif
        st.bt_c[1] = st.bt_c[0]; st.bt_r[1] = st.bt_r[0];
        st.bt_rp[1] = st.bt_rp[0]; st.bt_tk[1] = st.bt_tk[0]; st.bt_ep[1] = st.bt_ep[0];
        st.bt_c[0] = c0; st.bt_r[0] = r0; st.bt_rp[0] = st.brp; st.bt_tk[0] = st.btk; st.bt_ep[0] = st.bep;
#endif
        const colj_t col = tkp ? (colj_t)0 : (colj_t)(b.bc + 1);
#if MUT == 19
        const bool take = brp && (tkp || c > b.bb); // MUT19: ties keep the first column, not the min row
#else
        const bool take = brp && (tkp || c > b.bb || (c == b.bb && r < b.bi));
#endif
        const h_t nb = take ? c : b.bb;
        const rowi_t ni = take ? r : b.bi;
        const colj_t nj = take ? col : b.bj;
        b.bb = nb; b.bi = ni; b.bj = nj;
        if (brp) b.bc = col;
        if (bep)
        {
            sjob_t j;
            j.bi = ni; j.bj = nj; j.dr = false;
#if MUT == 9
            j.slot = b.jslot + 1;                     // MUT9: wrong store slot handed to the walker
#else
            j.slot = b.jslot;
#endif
            b.jslot++;
#ifndef __SYNTHESIS__
            {
                const int sl = (int)j.slot;
                if (elr[s2][sl] >= 0 && wc[s2][sl] != SNBK * elr[s2][sl])
                    fprintf(stderr, "SWG_STORE_LATE engine %d stream %d job %ld stored %d of %d words at job issue\n", B,
                            (int)s2, jn[s2], wc[s2][sl], SNBK * elr[s2][sl]);
                if (st.jpend[s2]) fprintf(stderr, "SWG_JOB_OVERRUN engine %d stream %d\n", B, (int)s2);
                jn[s2]++;
            }
#endif
            st.jpk[s2] = j;
            st.jpend[s2] = true;
        }
    }

    // ---- column carry (stream ph): the column in m1[m + 1] meets its row-m cell; swg_v4_dsph: rows 2p+1, 2p+2 in one
    //      DSP add (see DK); row 0 always takes (hacc = V, f = ~0, no DSP)
    hk_t ha2n[SPE + 1];
    hr_t ce2n[SPE + 1];
    bool tv2n[SPE + 1];
    rowi_t ci2n[SPE + 1];
#pragma HLS array_partition variable = ha2n type = complete
#pragma HLS array_partition variable = ce2n type = complete
#pragma HLS array_partition variable = tv2n type = complete
#pragma HLS array_partition variable = ci2n type = complete
    ha2n[1] = DspHs(st.v[0]); ce2n[1] = (hr_t)-1; tv2n[1] = true; ci2n[1] = 0;
    for (int p = 0; p < SPE / 2; p++)
    {
#pragma HLS unroll
        const int ma = 2 * p + 1, mb = 2 * p + 2;
        const bool two = mb < SPE;
        const int ib = two ? mb : ma;
        const ap_int<DK + 1> Va = DspV(st.v[ma]);
        const ap_int<DK + 1> Vb = two ? DspV(st.v[ib]) : (ap_int<DK + 1>)0;
        dp_t C = 0, AB = 0;
        C.range(DK - 1, 0) = st.ha1[ma + 1];
        C.range(DO_DA + DK - 1, DO_DA) = st.ce1[ma + 1];
        AB.range(DK - 1, 0) = (hk_t)Va;
        AB.range(DO_DA + DK, DO_DA) = (hr_t)Va;
        if (two)
        {
            C.range(DO_HB + DK - 1, DO_HB) = st.ha1[ib + 1];
            C.range(DO_DB + DK - 1, DO_DB) = st.ce1[ib + 1];
            AB.range(DO_HB + DK - 1, DO_HB) = (hk_t)Vb;
            AB.range(DO_DB + DK, DO_DB) = (hr_t)Vb;
        }
        dp_t P = C + AB;
#pragma HLS bind_op variable = P op = add impl = dsp latency = 0
        ha2n[ma + 1] = (hk_t)P.range(DK - 1, 0);
        ce2n[ma + 1] = (hr_t)P.range(DO_DA + DK, DO_DA);
        tv2n[ma + 1] = st.rvH[ma];
        ci2n[ma + 1] = st.ci1[ma + 1];
        if (two)
        {
            ha2n[ib + 1] = (hk_t)P.range(DO_HB + DK - 1, DO_HB);
            ce2n[ib + 1] = (hr_t)P.range(DO_DB + DK, DO_DB);
            tv2n[ib + 1] = st.rvH[ib];
            ci2n[ib + 1] = st.ci1[ib + 1];
        }
    }

    // ---- stage 2 (stream 1 - ph) from mid regs; stage 1 (stream ph) from cell regs; precompute (stream ph)
    vs_t v_n[SPE], ub_n[SPE];
    tx_t x_n[SPE], yb_n[SPE];
    bool fI_n[SPE], fb_n[SPE];
    tbp_t tb[SPE];
    cz_t zm_n[SPE], cim_n[SPE], cdm_n[SPE];
    vs_t vLm_n[SPE], uUm_n[SPE];
    tx_t xLm_n[SPE];
    bool fLm_n[SPE], fUm_n[SPE], rvm_n[SPE], rvS_n[SPE];
    ap_uint<2> dirm_n[SPE];
    vs_t sS_n[SPE];
    qv_t qc0_n[SPE], qc1_n[SPE], qn0_n[SPE], qn1_n[SPE];
#pragma HLS array_partition variable = v_n type = complete
#pragma HLS array_partition variable = x_n type = complete
#pragma HLS array_partition variable = ub_n type = complete
#pragma HLS array_partition variable = yb_n type = complete
#pragma HLS array_partition variable = fI_n type = complete
#pragma HLS array_partition variable = fb_n type = complete
#pragma HLS array_partition variable = tb type = complete
#pragma HLS array_partition variable = zm_n type = complete
#pragma HLS array_partition variable = cim_n type = complete
#pragma HLS array_partition variable = cdm_n type = complete
#pragma HLS array_partition variable = vLm_n type = complete
#pragma HLS array_partition variable = xLm_n type = complete
#pragma HLS array_partition variable = uUm_n type = complete
#pragma HLS array_partition variable = fLm_n type = complete
#pragma HLS array_partition variable = fUm_n type = complete
#pragma HLS array_partition variable = rvm_n type = complete
#pragma HLS array_partition variable = rvS_n type = complete
#pragma HLS array_partition variable = dirm_n type = complete
#pragma HLS array_partition variable = sS_n type = complete
#pragma HLS array_partition variable = qc0_n type = complete
#pragma HLS array_partition variable = qc1_n type = complete
#pragma HLS array_partition variable = qn0_n type = complete
#pragma HLS array_partition variable = qn1_n type = complete
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        // stage 2 (CellV3, second half)
        {
            const cz_t z = st.zm[i];                                   // z'' = z - 2 oe
            const int vo_i = (int)z - (int)st.uUm[i];                  // v' - oe = z'' - uS
            const int uo_i = (int)z - (int)st.vLm[i];                  // u' - oe = z'' - vS
            const cz_t di = (cz_t)(z - st.cim[i]);                     // z >= ci'', cd'' (max)
            const cz_t dd = (cz_t)(z - st.cdm[i]);
#if MUT == 18
            const bool fio = di < (cz_t)SC_Q;                          // MUT18: open/extend tie flipped (stock: ties extend)
#else
            const bool fio = di <= (cz_t)SC_Q;                         // extend iff H - I <= -open (ties extend)
#endif
            const bool fdo = dd <= (cz_t)SC_Q;
            const vs_t vo = (vs_t)vo_i, uo = (vs_t)uo_i;
            const tx_t xo = fio ? (tx_t)(SC_Q - di) : (tx_t)0;        // x' - oe
            const tx_t yo = fdo ? (tx_t)(SC_Q - dd) : (tx_t)0;
            if (st.rp2[i]) { SWG_RANGE(vo_i, 0, SC_VSMAX); SWG_RANGE(uo_i, 0, SC_VSMAX); SWG_RANGE(z, 0, SC_CMAX); }
            tb[i] = (tbp_t)st.dirm[i] | (st.fLm[i] ? (tbp_t)4 : (tbp_t)0) | (st.fUm[i] ? (tbp_t)8 : (tbp_t)0);
#if MUT == 8
            v_n[i] = vo; x_n[i] = xo; fI_n[i] = fio; // MUT8: the left state (and so hacc / Hd) also takes bubble cells
#else
            v_n[i] = st.rp2[i] ? vo : st.vLm[i]; // own state: hold on an invalid column
            x_n[i] = st.rp2[i] ? xo : st.xLm[i];
            fI_n[i] = st.rp2[i] ? fio : st.fLm[i];
#endif
            if (i + 1 < SPE) { ub_n[i + 1] = uo; yb_n[i + 1] = yo; fb_n[i + 1] = fdo; }
        }
        // stage 1 (CellV3, first half)
        {
#if MUT == 1
            const vs_t vL = st.v[i]; const tx_t xL = st.x[i]; const bool fL = st.fI[i]; // MUT1: no pair-boundary reset
#else
            const vs_t vL = st.tk1[i] ? (vs_t)(-SC_OE) : st.v[i];    // column -1: H = 0 -> V = 0 -> vS = -oe
            const tx_t xL = st.tk1[i] ? (tx_t)0 : st.x[i];            // column -1: I = NINF -> opens (x = oe)
            const bool fL = st.tk1[i] ? false : st.fI[i];
#endif
            const vs_t uU = (i == 0) ? (vs_t)(-SC_OE) : st.ub[i];     // row -1: H = 0 -> U = 0
            const tx_t yU = (i == 0) ? (tx_t)0 : st.yb[i];             // row -1: D = NINF -> opens
            const bool fU = (i == 0) ? false : st.fb[i];
            const vs_t s = st.sp1[i];
            const cz_t cI = (cz_t)vL + (cz_t)xL;
            const cz_t cD = (cz_t)uU + (cz_t)yU;
            const bool to_left = (cI >= cD) && (cI >= (cz_t)s);
            const bool to_up = !to_left && (cD >= (cz_t)s);
            zm_n[i] = to_left ? cI : (to_up ? cD : (cz_t)s);
            cim_n[i] = cI; cdm_n[i] = cD; vLm_n[i] = vL; xLm_n[i] = xL; uUm_n[i] = uU; fLm_n[i] = fL; fUm_n[i] = fU;
            dirm_n[i] = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
            rvm_n[i] = st.rv1[i];
        }
        // precompute s' for the stream-ph column entering PE i's stage 1 two cycles from now
        {
            const bool tkn = (i == 0) ? in_tok : st.tk1[i - 1];
            const char_t rn = (i == 0) ? in_r : st.r1[i - 1];
            const qv_t qn = tkn ? ((i == 0) ? st.qa[0] : st.qn0[i]) : st.qc0[i];
            constexpr int SMO = (int)SWG_FM - 2 * SC_OE, SXO = (int)SWG_FX - 2 * SC_OE; // s - 2 oe (s >= 2 oe - 1)
            const vs_t s = ((char_t)qn.range(1, 0) == rn) ? (vs_t)(SMO > 0 ? SMO : 0) : (vs_t)(SXO > 0 ? SXO : 0);
            sS_n[i] = s; rvS_n[i] = qn[2]; // swg_v4_dsph: the clamp t is applied one cycle later (from ha2, see commit)
            qc0_n[i] = st.qc1[i]; qc1_n[i] = qn;                          // ring: q_cur of stream ph
#ifdef CK_NO_TOK
            qn0_n[i] = st.qn1[i]; qn1_n[i] = in_tok ? st.qa[i] : st.qn0[i]; // ring: q_next of stream ph
#else
            // swg_v4_ck: PE i >= 2 first reads q_next 2i cycles after the token (2 stream turns or more), so its copy can
            // wait one stream turn: st.tk1[0] is in_tok of 2 cycles ago (same stream), and the staging regs qa of that
            // stream are unchanged then (no staging shift is applied in a token turn: qfull was set before it).
#if MUT == 22
            const bool qtk = (i < 1) ? in_tok : st.tk1[0]; // MUT22: PE 1 also copies late (reads a stale q_next)
#else
            const bool qtk = (i < 2) ? in_tok : st.tk1[0];
#endif
            qn0_n[i] = st.qn1[i]; qn1_n[i] = qtk ? st.qa[i] : st.qn0[i];   // ring: q_next of stream ph
#endif
        }
    }

    // ---- deskew + store (stream 1 - ph; row 32g + r delayed by 2 (31 - r)), address {slot, column} in set s2
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        st.dly[i] = (st.dly[i] << 4) | (dly_t)tb[i];
    }
    for (int g = 0; g < SNBK; g++)
    {
#pragma HLS unroll
        const int top = SG * g + SG - 1;
        bw_t w = 0;
        for (int r = 0; r < SG; r++)
        {
#pragma HLS unroll
            const int i = SG * g + r;
            const int D = 2 * (SG - 1 - r);
            w.range(4 * r + 3, 4 * r) = (D == 0) ? tb[i] : (tbp_t)st.dly[i].range(4 * D + 3, 4 * D);
        }
        ap_uint<SL_LOG> c = st.gc1[g];
        slot_t pc = st.gp1[g];
        if (st.tk2[top]) { c = 0; pc++; }
        // swg_v4_fo: commit last cycle's pending word, then register this cycle's
#if defined(CK_URAM)
        if (st.pwv[g])
        {
            mem[g][((ap_uint<SL_LOG + 3>)st.pws[g] << (SL_LOG + 2)) | (ap_uint<SL_LOG + 3>)st.pwa[g]] = st.pww[g];
#elif defined(CK_NO_PWS)
        if (st.pwv[g])
        {
            if (st.pws[g] == 0) mem[0][g][st.pwa[g]] = st.pww[g];
            else mem[1][g][st.pwa[g]] = st.pww[g];
#else
        if (st.pwv0[g]) mem[0][g][st.pwa[g]] = st.pww[g];
        if (st.pwv1[g]) mem[1][g][st.pwa[g]] = st.pww[g];
        if (st.pwv0[g] || st.pwv1[g])
        {
#endif
#ifndef __SYNTHESIS__
            if (st.pwt[g] && g == 0) wc[(int)st.pws[g]][st.pwp[g]] = 0;
            wc[(int)st.pws[g]][st.pwp[g]]++;
#endif
        }
        st.pwv[g] = st.rp2[top];
        st.pws[g] = s2;
        st.pwv0[g] = st.rp2[top] && s2 == 0;
        st.pwv1[g] = st.rp2[top] && s2 == 1;
        st.pwa[g] = ((ap_uint<SL_LOG + 2>)pc << SL_LOG) | (ap_uint<SL_LOG + 2>)c;
        st.pww[g] = w;
#ifndef __SYNTHESIS__
        st.pwt[g] = st.tk2[top]; st.pwp[g] = (int)pc;
#endif
        const ap_uint<SL_LOG> cn = st.rp2[top] ? (ap_uint<SL_LOG>)(c + 1) : st.gc1[g];
        const slot_t pn = st.rp2[top] ? pc : st.gp1[g];
        st.gc1[g] = st.gc0[g]; st.gp1[g] = st.gp0[g]; // ring: next cycle's stage-2 stream is this cycle's ph
        st.gc0[g] = cn; st.gp0[g] = pn;
    }

    // ---- commit cell / carry registers
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        st.v[i] = v_n[i]; st.x[i] = x_n[i]; st.fI[i] = fI_n[i];
        st.rvH[i] = st.rvm[i];
        if (i > 0) { st.ub[i] = ub_n[i]; st.yb[i] = yb_n[i]; st.fb[i] = fb_n[i]; }
        st.zm[i] = zm_n[i]; st.cim[i] = cim_n[i]; st.cdm[i] = cdm_n[i]; st.vLm[i] = vLm_n[i]; st.xLm[i] = xLm_n[i];
        st.uUm[i] = uUm_n[i]; st.fLm[i] = fLm_n[i]; st.fUm[i] = fUm_n[i]; st.dirm[i] = dirm_n[i];
        st.rvm[i] = rvm_n[i];
#if MUT == 17
        st.sp1[i] = st.sS[i];                                          // MUT17: no clamp
#else
        {
            // swg_v4_dsph: Hd = H(i-1, j-1) is now the DSP's registered hacc ha2[i] (it was hs[i - 1] one cycle earlier);
            // the column's token flag moved with it from tk1[i - 1] to tk2[i - 1]. t = max(-Hd - 2 oe, 0).
            const hk_t D0 = (i == 0 || st.tk2[i == 0 ? 0 : i - 1]) ? (hk_t)0 : st.ha2[i];
            const vs_t t = (D0 < (hk_t)(-2 * SC_OE)) ? (vs_t)(-2 * SC_OE - (int)D0) : (vs_t)0;
            st.sp1[i] = (st.sS[i] > t) ? st.sS[i] : t;
        }
#endif
        st.rv1[i] = st.rvS[i];
        st.sS[i] = sS_n[i]; st.rvS[i] = rvS_n[i];
        st.qc0[i] = qc0_n[i]; st.qc1[i] = qc1_n[i]; st.qn0[i] = qn0_n[i]; st.qn1[i] = qn1_n[i];
    }
    st.brp = st.rp1[SPE]; st.btk = st.tk1[SPE]; st.bep = st.ep1[SPE];
    for (int m = SPE; m > 1; m--)
    {
#pragma HLS unroll
        // m2[m-1] -> m1[m]; swg_v4_dsph: row m - 2's take applied here (row 0 always takes)
        const bool tk = (m == 2) || DspTake(st.ce2[m - 1], st.tv2[m - 1]);
        st.ce1[m] = tk ? (hk_t)-1 : (hk_t)st.ce2[m - 1].range(DK - 1, 0); // f = ~e, e = take ? 0 : d
        st.ci1[m] = tk ? (rowi_t)(m - 2) : st.ci2[m - 1];
        st.ha1[m] = st.ha2[m - 1];
    }
    for (int m = 1; m <= SPE; m++)
    {
#pragma HLS unroll
        st.ce2[m] = ce2n[m]; st.tv2[m] = tv2n[m]; st.ci2[m] = ci2n[m]; // m1[m] -> m2[m] (m = SPE: to the bottom)
        st.ha2[m] = ha2n[m];                                         // hacc of the column now in m2[m] = H(m - 1, j)
    }
    // column chain: m2[PE-1] -> m1[PE] ... m1[0] -> m2[0], input reg -> m1[0]
    {
        bool rp2o[SPE], tk2o[SPE], ep2o[SPE];
        char_t r2o[SPE];
#pragma HLS array_partition variable = rp2o type = complete
#pragma HLS array_partition variable = tk2o type = complete
#pragma HLS array_partition variable = ep2o type = complete
#pragma HLS array_partition variable = r2o type = complete
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            rp2o[i] = st.rp2[i]; tk2o[i] = st.tk2[i]; ep2o[i] = st.ep2[i]; r2o[i] = st.r2[i];
        }
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            st.rp2[i] = st.rp1[i]; st.tk2[i] = st.tk1[i]; st.ep2[i] = st.ep1[i]; st.r2[i] = st.r1[i];
        }
        for (int i = SPE; i > 0; i--)
        {
#pragma HLS unroll
            st.rp1[i] = rp2o[i - 1]; st.tk1[i] = tk2o[i - 1]; st.ep1[i] = ep2o[i - 1]; st.r1[i] = r2o[i - 1];
        }
        st.rp1[0] = st.rpi; st.tk1[0] = st.tki; st.ep1[0] = st.epi; st.r1[0] = st.ri;
        st.rpi = in_vld; st.tki = in_tok; st.epi = in_eop; st.ri = in_r;
    }

    // ---- query staging of stream ph (next pair, from its loader FIFOs; one base per cycle of this stream)
    // v4_qr: the shift decided in this stream's previous turn is applied now, so the 256-wide qb mux select is a
    // register (a.psh) instead of the qfull / more / qleft chain; qfull rises when the last base is applied, one
    // stream turn later than before (the token still waits for qfull, so the pair just starts one turn later).
    const bool qsh = a.psh;
    const qv_t qbase = a.pbase;
    if (a.psh && a.pfin) a.qfull = true;
    a.psh = false; a.pfin = false;
    if (in_tok) { a.qcnt = 0; a.qfull = false; a.hq = false; }
    if (!a.qfull && a.more)
    {
        if (!a.hq)
        {
            ln_t l;
            const bool gl = ph ? qls[1].read_nb(l) : qls[0].read_nb(l);
            if (gl) { a.qlq = l; a.hq = true; }
        }
        if (a.qleft == 0 && a.hq)
        {
            sw_t w;
            const bool gq = ph ? qws[1].read_nb(w) : qws[0].read_nb(w);
            if (gq) { a.qw = w; a.qleft = 64; }
        }
        if (a.qleft > 0)
        {
            a.psh = true;
            a.pbase = (qv_t)a.qw.range(1, 0) | ((a.qcnt < a.qlq) ? (qv_t)4 : (qv_t)0);
            a.qw >>= 2;
            a.qleft--;
            a.pfin = (a.qcnt == SPE - 1);
            a.qcnt++;
        }
    }
    {
        qv_t qo[SPE];
#pragma HLS array_partition variable = qo type = complete
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            qo[i] = st.qa[i];
            st.qa[i] = st.qb[i];
        }
        // forward order: base 0 enters at the top end and ends at PE 0 after SPE shifts (of this stream)
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            st.qb[i] = qsh ? ((i == SPE - 1) ? qbase : qo[i + 1]) : qo[i];
        }
    }

#ifdef CK_URAM
    // ---- walker column read (swg_v4_cku): one per cycle, for set s2 (the set the store is not writing this cycle), so
    // each walker reads every other cycle; credit-gated as below.
    {
        ap_uint<1> cin[2];
        for (int t = 0; t < 2; t++)
        {
#pragma HLS unroll
            bool cd;
            cin[t] = crd[t].read_nb(cd) ? 1 : 0;
        }
        const ap_uint<1> s = s2;
        const sreq_t rq = s ? st.rs[1] : st.rs[0];
        const ap_uint<4> crs = s ? st.cr[1] : st.cr[0];
        const bool iss = rq.c >= 0 && crs != 0;
#ifdef CK_PKREG
        for (int t = 0; t < 2; t++)
        {
#pragma HLS unroll
            if (st.pkv[t])
            {
#ifndef __SYNTHESIS__
                if (words[t].size() >= 8) { fprintf(stderr, "SWG_WORDS_OVERFLOW engine %d stream %d\n", B, t); abort(); }
#endif
                words[t].write_nb(st.pk[t]); // the credit was taken at the read: never full
            }
            st.pkv[t] = iss && s == (ap_uint<1>)t;
        }
#endif
        if (iss)
        {
            const ap_uint<SL_LOG + 3> ad = ((ap_uint<SL_LOG + 3>)s << (SL_LOG + 2)) | ((ap_uint<SL_LOG + 3>)rq.slot << SL_LOG) |
                                          (ap_uint<SL_LOG + 3>)(rq.c & (SL - 1));
            bw_t bk[SNBK];
#pragma HLS array_partition variable = bk type = complete
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                bk[g] = mem[g][ad];
            }
            const ap_uint<4> g = rq.g;
            spkt_t p;
            p.w = ((win_t)bk[g] << (4 * SG)) | (win_t)(g == 0 ? (bw_t)0 : bk[g - 1]);
            p.ep = rq.ep;
#ifdef CK_PKREG
            if (s == 0) { st.pk[0] = p; st.rs[0].c--; }
            else { st.pk[1] = p; st.rs[1].c--; }
#else
#ifndef __SYNTHESIS__
            if (words[(int)s].size() >= 8) { fprintf(stderr, "SWG_WORDS_OVERFLOW engine %d stream %d\n", B, (int)s); abort(); }
#endif
            if (s == 0) { words[0].write_nb(p); st.rs[0].c--; }
            else { words[1].write_nb(p); st.rs[1].c--; }
#endif
        }
        for (int t = 0; t < 2; t++)
        {
#pragma HLS unroll
            st.cr[t] = st.cr[t] + cin[t] - ((iss && s == (ap_uint<1>)t) ? 1 : 0);
        }
    }
#else
    // ---- walker column reads (one per set per cycle)
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        bool cd;
        const ap_uint<1> cin_s = crd[s].read_nb(cd) ? 1 : 0;
        const bool iss = st.rs[s].c >= 0 && st.cr[s] != 0;
#ifdef CK_PKREG
        if (st.pkv[s])
        {
#ifndef __SYNTHESIS__
            if (words[s].size() >= 8) { fprintf(stderr, "SWG_WORDS_OVERFLOW engine %d stream %d\n", B, s); abort(); }
#endif
            words[s].write_nb(st.pk[s]); // the credit was taken at the read: never full
        }
        st.pkv[s] = iss;
#endif
        if (iss)
        {
            const ap_uint<SL_LOG + 2> ad = ((ap_uint<SL_LOG + 2>)st.rs[s].slot << SL_LOG) | (ap_uint<SL_LOG + 2>)(st.rs[s].c & (SL - 1));
            bw_t bk[SNBK];
#pragma HLS array_partition variable = bk type = complete
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                bk[g] = mem[s][g][ad];
            }
            const ap_uint<4> g = st.rs[s].g;
            spkt_t p;
            p.w = ((win_t)bk[g] << (4 * SG)) | (win_t)(g == 0 ? (bw_t)0 : bk[g - 1]);
            p.ep = st.rs[s].ep;
#ifndef __SYNTHESIS__
            if (words[s].size() >= 8) { fprintf(stderr, "SWG_WORDS_OVERFLOW engine %d stream %d\n", B, s); abort(); }
#endif
#ifdef CK_PKREG
            st.pk[s] = p;
#else
            words[s].write_nb(p); // a credit was held: never full
#endif
            st.rs[s].c--;
        }
        st.cr[s] = st.cr[s] + cin_s - (iss ? 1 : 0);
    }
#endif

    // ---- rotate the per-stream ring: next cycle's stream ph is this cycle's 1 - ph
    st.cs0 = b;
    st.cs1 = a;
    st.ph = s2;
    return st.alive;
}

#ifndef __SYNTHESIS__
// csim: poison every register that is not control (don't-care until a valid column / token / eop reaches it). Called
// at power-on and at every call arm: in hardware these hold whatever the previous call left.
template <class T> static inline void PZc(T &x, unsigned &l) { l = l * 1103515245u + 12345u; x = (T)(l >> 7); }
static inline void PZc(bool &x, unsigned &l) { l = l * 1103515245u + 12345u; x = (l >> 13) & 1; }
template <int B>
static void FillPoison(FillSt &st)
{
    static unsigned l = 4242u + B;
    for (int i = 0; i <= SPE; i++) { PZc(st.r1[i], l); PZc(st.ce1[i], l); PZc(st.ce2[i], l); PZc(st.ci1[i], l); PZc(st.ci2[i], l); PZc(st.ha1[i], l); PZc(st.ha2[i], l); PZc(st.tv2[i], l); }
    for (int i = 0; i < SPE; i++)
    {
        PZc(st.r2[i], l); PZc(st.qn0[i], l); PZc(st.qn1[i], l); PZc(st.qc0[i], l); PZc(st.qc1[i], l);
        PZc(st.sS[i], l); PZc(st.sp1[i], l);
        PZc(st.rvS[i], l); PZc(st.rv1[i], l); PZc(st.rvm[i], l); PZc(st.rvH[i], l);
        PZc(st.zm[i], l); PZc(st.cim[i], l); PZc(st.cdm[i], l); PZc(st.vLm[i], l); PZc(st.xLm[i], l); PZc(st.uUm[i], l);
        PZc(st.fLm[i], l); PZc(st.fUm[i], l); PZc(st.dirm[i], l);
        PZc(st.v[i], l); PZc(st.x[i], l); PZc(st.ub[i], l); PZc(st.yb[i], l); PZc(st.fI[i], l); PZc(st.fb[i], l);
        unsigned r[8];
        for (int t = 0; t < 8; t++) PZc(r[t], l);
        st.dly[i] = 0;
        for (int t = 0; t < 8; t++) st.dly[i] = (st.dly[i] << 32) | r[t];
    }
    for (int g = 0; g < SNBK; g++) { PZc(st.gc0[g], l); PZc(st.gc1[g], l); }
    PZc(st.cs0.bb, l); PZc(st.cs0.bi, l); PZc(st.cs0.bj, l); PZc(st.cs0.bc, l);
    PZc(st.cs1.bb, l); PZc(st.cs1.bi, l); PZc(st.cs1.bj, l); PZc(st.cs1.bc, l);
    for (int t = 0; t < 2; t++) { PZc(st.bt_c[t], l); PZc(st.bt_r[t], l); }
    PZc(st.k.sm, l); PZc(st.k.sx, l); PZc(st.k.oe, l); PZc(st.k.e, l); PZc(st.k.sm0, l); PZc(st.k.sx0, l); PZc(st.k.q, l);
}
#endif

// Power-on state (once; a call arms through the call command). Only control is reset.
static inline void FCsPowerOn(FCs &c)
{
#pragma HLS inline
    c.n = 0; c.ninj = 0; c.more = false; c.col = SL; c.lr = 0; c.have_meta = false; c.m.lq = 0; c.m.lr = 0;
    c.rw = 0; c.qw = 0; c.qleft = 0; c.qcnt = 0; c.qfull = false; c.hq = false; c.qlq = 0; c.psh = false; c.pfin = false; c.pbase = 0; c.ic = 0; c.jslot = 0;
    c.bb = 0; c.bi = 0; c.bj = 0; c.bc = 0;
}
template <int B>
static void FillPowerOn(FillSt &st)
{
#pragma HLS inline
    st.n = 0; st.ndone = 0; st.alive = false; st.ph = 0; st.drop = false;
    FCsPowerOn(st.cs0); FCsPowerOn(st.cs1);
    for (int s = 0; s < 2; s++)
    {
        st.dc[s] = 0; st.jpend[s] = false;
        st.jpk[s].bi = 0; st.jpk[s].bj = 0; st.jpk[s].slot = 0; st.jpk[s].dr = false;
        st.rs[s].g = 0; st.rs[s].c = -1; st.rs[s].slot = 0; st.rs[s].ep = 0;
    }
    st.rpi = false; st.tki = false; st.epi = false; st.ri = 0;
    st.brp = false; st.btk = false; st.bep = false;
    st.cr[0] = 8; st.cr[1] = 8;
    st.pkv[0] = false; st.pkv[1] = false;
    for (int t = 0; t < 2; t++) { st.bt_rp[t] = false; st.bt_tk[t] = false; st.bt_ep[t] = false; st.bt_c[t] = 0; st.bt_r[t] = 0; }
    for (int i = 0; i <= SPE; i++)
    {
#pragma HLS unroll
        st.rp1[i] = false; st.tk1[i] = false; st.ep1[i] = false;
    }
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        st.rp2[i] = false; st.tk2[i] = false; st.ep2[i] = false;
    }
    for (int g = 0; g < SNBK; g++)
    {
#pragma HLS unroll
        st.gp0[g] = 3; st.gp1[g] = 3; st.pwv[g] = false; st.pwv0[g] = false; st.pwv1[g] = false;
    }
#ifndef __SYNTHESIS__
    for (int i = 0; i < SPE; i++) { st.qa[i] = (i * 7 + B) & 7; st.qb[i] = (i * 5 + B) & 7; }
    FillPoison<B>(st);
#endif
}

// ------------------------------------------------------------------------------------------------------ walker
// swg_short3 walker (v2, free-running hls::task like the fill; call-agnostic: it serves jobs as they come, so the
// epoch simply never resets). Step critical path shortened (chip: enable / alive -> 64:1 MUXF7/F8 window read ->
// decode -> r, 10 levels):
//  - window columns are kept ALIGNED: a packet (rows lo .. lo+63 of one column) is stored shifted left by 4 (63 - rr),
//    so the current row's pointer is always the top nibble of A0 (no read mux); a move up shifts every buffered
//    column left by 4 (rows below the walk are never needed again); a move left pops A0 <- A1 <- A2;
//  - a packet only lands in a register (aligned by the registered rr, plus 4 more if this cycle's step moves up), and
//    the step uses registered columns only: no FIFO-data -> decode path. 3 buffered columns keep runs of left moves
//    at one step per cycle;
//  - no loop exit / per-call alive, all I/O non-blocking (out / done written only when not full; the step waits).
#define ST_MM 0
#define ST_INS 1
#define ST_DEL 2
struct WalkSt
{
    ap_uint<2> phase;    // 0 idle, 1 request, 2 step
    ap_int<11> r, c;
    ap_uint<6> rr;       // r - lo (window row of the current cell, 1..63 while stepping)
    win_t A0, A1, A2;    // aligned columns c, c-1, c-2 (current row at nibble 63)
    ap_uint<2> nv;       // buffered columns (0..3)
    ep_t ep;
    ap_uint<2> slot;
    ap_uint<64> acc;
    ln_t len;
    ap_uint<2> st;       // MM / INS / DEL
    bool init;           // next step is the first of the walk (StateInit)
    rowi_t bi;
    colj_t bj;
    bool dr;             // the job's drop flag (to the last record)
};

static inline void WalkPowerOn(WalkSt &w)
{
#pragma HLS inline
    w.phase = 0; w.r = 0; w.c = 0; w.rr = 0; w.A0 = 0; w.A1 = 0; w.A2 = 0; w.nv = 0; w.ep = 0; w.slot = 0; w.acc = 0;
    w.len = 0; w.st = ST_MM; w.init = true; w.bi = 0; w.bj = 0; w.dr = false;
}

// returns busy (csim stepper only)
static bool WalkIter(WalkSt &w, hls::stream<sjob_t> &jobs, hls::stream<sreq_t> &req, hls::stream<spkt_t> &words,
                     hls::stream<bool> &crd, hls::stream<sout_t> &out, hls::stream<bool> &done)
{
#pragma HLS inline
    bool busy = w.phase != 0;
    if (w.phase == 0)
    {
        sjob_t j;
        if (jobs.read_nb(j))
        {
            w.r = (ap_int<11>)j.bi; w.c = (ap_int<11>)j.bj; w.bi = j.bi; w.bj = j.bj; w.slot = j.slot; w.dr = j.dr;
            w.acc = 0; w.len = 0; w.st = ST_MM; w.init = true; w.phase = 1;
#if MUT == 7
            w.ep = 0; // MUT7: epoch restarts per job (stale packets of the previous walk can match)
#endif
            busy = true;
        }
    }
    else if (w.phase == 1)
    {
        const ap_uint<4> g = (ap_uint<4>)(w.r >> 5);
        sreq_t q;
        q.g = g; q.c = w.c; q.slot = w.slot; q.ep = w.ep + 1;
        if (req.write_nb(q))
        {
            w.ep++;
            w.rr = (ap_uint<6>)((w.r & 31) + 32); // r - lo, lo = 32 (g - 1)
            w.nv = 0;
            w.phase = 2;
        }
    }
    else
    {
        // ---- step from registered state only
        const ap_uint<4> pt = (ap_uint<4>)w.A0.range(4 * 63 + 3, 4 * 63);
        const ap_uint<2> d = pt.range(1, 0);
        const ap_uint<2> se = w.init ? (d == 2 ? (ap_uint<2>)ST_MM : (d == 3 ? (ap_uint<2>)ST_DEL : (ap_uint<2>)ST_INS)) : w.st;
        ap_uint<3> code;
        ap_uint<2> ns = se;
        bool mv_up = false, mv_left = false;
        if (se == ST_MM)
        {
            if (d == 2) { code = 2; mv_up = true; mv_left = true; }
            else if (d == 3) { code = 4; ns = ST_DEL; }
            else if (d == 1) { code = 4; ns = ST_INS; }
            else code = 0;
        }
        else if (se == ST_DEL) { code = 3; mv_up = true; ns = pt[3] ? (ap_uint<2>)ST_DEL : (ap_uint<2>)ST_MM; }
        else { code = 1; mv_left = true; ns = pt[2] ? (ap_uint<2>)ST_INS : (ap_uint<2>)ST_MM; }
        const bool stop = (code == 0) || w.r == 0 || w.c == 0;
        const ln_t len1 = w.len + 1;
        const ap_uint<64> acc1 = (w.acc >> 4) | ((ap_uint<64>)code << 60);
        const bool emit = stop || ((len1 & (CPW - 1)) == 0);
        const bool room = !emit || (!out.full() && (!stop || !done.full()));
        const bool adv = (w.nv != 0) && (!mv_left || w.nv >= 2 || stop) && room;
        const bool up = adv && mv_up && !stop;
        const bool left = adv && mv_left && !stop;
#if MUT == 5
        const bool restart = false; // MUT5 removes the window restart
#else
        const bool restart = up && (w.rr == 1); // r - 1 == lo
#endif
        // ---- packet in: aligned by the rr this step leaves (registered rr, one more nibble on a move up)
        const ap_uint<2> nvc = left ? (ap_uint<2>)(w.nv - 1) : w.nv; // buffered after this step
        bool got = false;
        win_t ain = 0;
        if (w.nv != 3)
        {
            spkt_t k;
            const bool rd = words.read_nb(k);
            if (rd) crd.write_nb(true); // credit back for every packet consumed, stale or not (depth 8 >= credits)
#if MUT == 6
            if (rd) // MUT6: no epoch check (stale packets accepted)
#else
            if (rd && k.ep == w.ep)
#endif
            {
                got = true;
                const win_t a0 = k.w << (4 * (63 - (int)w.rr));
#if MUT == 13
                ain = a0; // MUT13: alignment ignores this cycle's move up
#else
                ain = up ? (win_t)(a0 << 4) : a0;
#endif
            }
        }
        // ---- buffer update
        win_t n0 = w.A0, n1 = w.A1, n2 = w.A2;
        if (left) { n0 = w.A1; n1 = w.A2; }
        if (up) { n0 <<= 4; n1 <<= 4; n2 <<= 4; }
        if (got)
        {
            if (nvc == 0) n0 = ain;
            else if (nvc == 1) n1 = ain;
            else n2 = ain;
        }
        w.A0 = n0; w.A1 = n1; w.A2 = n2;
        w.nv = got ? (ap_uint<2>)(nvc + 1) : nvc;
        if (adv)
        {
            w.init = false;
            w.st = ns;
            w.acc = acc1;
            w.len = len1;
            if (emit)
            {
                sout_t o; o.d = acc1; o.len = len1; o.last = stop; o.bi = w.bi; o.bj = w.bj; o.dr = w.dr;
                out.write_nb(o); // room checked above
            }
            if (stop)
            {
                done.write_nb(true); // room checked above
                w.phase = 0;
            }
            if (up) { w.r--; w.rr--; }
            if (left) w.c--;
            if (restart)
            {
                w.phase = 1;
#if MUT == 10
                w.init = true; // MUT10: gap state lost at a window restart
#endif
            }
        }
    }
    return busy;
}

// ------------------------------------------------------------------------------------------------------ I/O
static inline sw_t Pack64(const ap_uint<FAST_BEAT_BITS> &b)
{
#pragma HLS inline
    sw_t w;
    for (int j = 0; j < 64; j++)
    {
#pragma HLS unroll
        w.range(2 * j + 1, 2 * j) = b.range(8 * j + 1, 8 * j);
    }
    return w;
}

#define LKC 8 // batches per length chunk (one burst of LKC * N_BLOCKS lengths per array)
static void LoaderQ(const ap_uint<FAST_BEAT_BITS> *querys, int n_kb, hls::stream<ln_t> &lqs,
                    hls::stream<sw_t> (&qws)[N_BLOCKS][2], hls::stream<ln_t> (&qls)[N_BLOCKS][2])
{
#pragma HLS inline off
    const int QB = MAX_QUERY_LENGTH / 64;
LdQ:
    for (int kb = 0; kb < n_kb; kb++)
    {
#pragma HLS loop_tripcount min = 64 max = 64
    LdQl:
        for (int b = 0; b < N_BLOCKS; b++) // swg_v2: each pair's Lq goes with its query (row-valid bits)
        {
#pragma HLS pipeline II = 1
            qls[b][kb & 1].write(lqs.read());
        }
    LdQBurst:
        for (int i = 0; i < N_BLOCKS * QB; i++) // one burst per batch: block-major, pair b at beats [b*QB, (b+1)*QB)
        {
#pragma HLS pipeline II = 1
            qws[i / QB][kb & 1].write(Pack64(querys[kb * N_BLOCKS * QB + i])); // stream = pair parity
        }
    }
}

static void LoaderR(const ap_uint<FAST_BEAT_BITS> *references, const idx_t *ql, const idx_t *rl, int n_kb, sc_t k,
                    hls::stream<scmd_t> (&cmds)[N_BLOCKS], hls::stream<sw_t> (&rws)[N_BLOCKS][2],
                    hls::stream<smeta_t> (&metas)[N_BLOCKS][2], hls::stream<ln_t> &lqs)
{
#pragma HLS inline off
    const int RB = MAX_REFERENCE_LENGTH / 64;
LdCmd:
    for (int b = 0; b < N_BLOCKS; b++) // the call command arms each free-running fill (count, scoring)
    {
#pragma HLS pipeline II = 1
        scmd_t c;
        c.n = (cnt_t)n_kb;
        c.k = k;
        cmds[b].write(c);
    }
    idx_t lq[LKC * N_BLOCKS], lr[LKC * N_BLOCKS];
LdChunk:
    for (int k0 = 0; k0 < n_kb; k0 += LKC)
    {
#pragma HLS loop_tripcount min = 8 max = 8
        const int nk = (n_kb - k0 < LKC) ? n_kb - k0 : LKC;
    LdLq:
        for (int i = 0; i < nk * N_BLOCKS; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = LKC * N_BLOCKS max = LKC * N_BLOCKS
            lq[i] = ql[k0 * N_BLOCKS + i];
            lqs.write((ln_t)ql[k0 * N_BLOCKS + i]); // swg_v2: to LoaderQ (FIFO depth 2 * LKC * N_BLOCKS: never blocks)
        }
    LdLr:
        for (int i = 0; i < nk * N_BLOCKS; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = LKC * N_BLOCKS max = LKC * N_BLOCKS
            lr[i] = rl[k0 * N_BLOCKS + i];
        }
    LdBatchR:
        for (int k = 0; k < nk; k++)
        {
#pragma HLS loop_tripcount min = LKC max = LKC
        LdMeta:
            for (int b = 0; b < N_BLOCKS; b++)
            {
#pragma HLS pipeline II = 1
                smeta_t m;
                m.lq = lq[k * N_BLOCKS + b];
                m.lr = lr[k * N_BLOCKS + b];
                metas[b][(k0 + k) & 1].write(m);
            }
        LdRBurst:
            for (int i = 0; i < N_BLOCKS * RB; i++)
            {
#pragma HLS pipeline II = 1
                rws[i / RB][(k0 + k) & 1].write(Pack64(references[(k0 + k) * N_BLOCKS * RB + i]));
            }
        }
    }
}

typedef ap_uint<FAST_BEAT_BITS> beat_t;
typedef ap_uint<32 * N_BLOCKS> sij_t; // engine b: bits [32b, 32b+16) = tb_i, [32b+16, 32b+32) = tb_j

// Gather (no AXI): per batch, all engines' paths (walker kb & 1) in parallel, the ij record from the last records (max
// cell), then a fixed FAST_TB_BEATS beats (codes past the path are 0 = the terminating 0; the host stops at code 0).
// Paths longer than 2L codes (oracle OVERFLOW) keep their first 2L codes.
static void Gather(int n_kb, hls::stream<sout_t> (&outs)[N_BLOCKS][2], hls::stream<beat_t> &beats,
                   hls::stream<sij_t> &ijs)
{
#pragma HLS inline off
    ap_uint<64> pb[N_BLOCKS][PW];
    ln_t len[N_BLOCKS];
    rowi_t ti[N_BLOCKS];
    colj_t tj[N_BLOCKS];
    bool dr[N_BLOCKS];
#pragma HLS array_partition variable = dr type = complete
#pragma HLS array_partition variable = pb type = complete dim = 1
#pragma HLS array_partition variable = pb type = cyclic factor = WPB dim = 2
#pragma HLS array_partition variable = len type = complete
#pragma HLS array_partition variable = ti type = complete
#pragma HLS array_partition variable = tj type = complete
GaBatch:
    for (int kb = 0; kb < n_kb; kb++)
    {
#pragma HLS loop_tripcount min = 64 max = 64
        bool fin[N_BLOCKS];
        ap_uint<7> wi[N_BLOCKS];
#pragma HLS array_partition variable = fin type = complete
#pragma HLS array_partition variable = wi type = complete
        for (int b = 0; b < N_BLOCKS; b++)
        {
#pragma HLS unroll
            fin[b] = false;
            wi[b] = 0;
        }
        bool all = false;
    GaGather:
        while (!all)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = 16 max = 16
            bool a = true;
            for (int b = 0; b < N_BLOCKS; b++)
            {
#pragma HLS unroll
                const bool f0 = fin[b]; // registered (start of iteration)
                if (!f0)
                {
                    sout_t o;
                    const bool got = (kb & 1) ? outs[b][1].read_nb(o) : outs[b][0].read_nb(o);
                    if (got)
                    {
                        ap_uint<64> d = o.d;
                        if (o.last)
                        {
                            const ap_uint<4> r = o.len.range(3, 0);
                            if (r != 0) d >>= (64 - 4 * (int)r);
                            len[b] = o.len;
                            ti[b] = o.bi;
                            tj[b] = o.bj;
                            dr[b] = o.dr;
                            fin[b] = true;
                        }
                        if (wi[b] < PW) pb[b][wi[b]] = d;
                        wi[b]++;
                    }
                }
                a = a && f0;
            }
            // exit one iteration after the last engine finished (registered fin flags only)
            all = a;
        }
        sij_t ij = 0;
        for (int b = 0; b < N_BLOCKS; b++)
        {
#pragma HLS unroll
            // tb_i bit 15 = the fill's sticky drop flag (host sees a negative tb_i -> mismatch; swgs3_card.sh stops)
            ij.range(32 * b + 15, 32 * b) = (ap_uint<16>)ti[b] | (dr[b] ? (ap_uint<16>)0x8000 : (ap_uint<16>)0);
            ij.range(32 * b + 31, 32 * b + 16) = (ap_uint<16>)tj[b];
        }
        ijs.write(ij);
    GaBeats:
        for (int t = 0; t < FAST_TB_BEATS; t++)
        {
#pragma HLS pipeline II = 1
            beat_t beat = 0;
            for (int b = 0; b < N_BLOCKS; b++)
            {
#pragma HLS unroll
                for (int k = 0; k < RPB; k++)
                {
#pragma HLS unroll
                    const int idx = t * RPB + k;
                    const ap_uint<64> wd = pb[b][idx / CPW];
                    const int o = (idx & (CPW - 1));
                    ap_uint<8> code = (idx < (int)len[b]) ? (ap_uint<8>)wd.range(4 * o + 3, 4 * o) : (ap_uint<8>)0;
                    beat.range(8 * (k * N_BLOCKS + b) + 7, 8 * (k * N_BLOCKS + b)) = code;
                }
            }
            beats.write(beat);
        }
    }
}

// AxiW: the only gmem2 user. Per chunk of LKC batches: LKC * FAST_TB_BEATS contiguous beats (one burst train), then
// tb_is / tb_js of the chunk (one burst each).
static void AxiW(int n_kb, hls::stream<beat_t> &beats, hls::stream<sij_t> &ijs, beat_t *tb_streams, idx_t *tb_is,
                 idx_t *tb_js)
{
#pragma HLS inline off
    idx_t tib[LKC * N_BLOCKS], tjb[LKC * N_BLOCKS];
#pragma HLS array_partition variable = tib type = cyclic factor = N_BLOCKS
#pragma HLS array_partition variable = tjb type = cyclic factor = N_BLOCKS
AwChunk:
    for (int k0 = 0; k0 < n_kb; k0 += LKC)
    {
#pragma HLS loop_tripcount min = 8 max = 8
        const int nk = (n_kb - k0 < LKC) ? n_kb - k0 : LKC;
    AwBeats:
        for (int i = 0; i < nk * FAST_TB_BEATS; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = LKC * FAST_TB_BEATS max = LKC * FAST_TB_BEATS
            if ((i % FAST_TB_BEATS) == 0)
            {
                const sij_t ij = ijs.read();
                const int k = i / FAST_TB_BEATS;
                for (int b = 0; b < N_BLOCKS; b++)
                {
#pragma HLS unroll
                    tib[k * N_BLOCKS + b] = (idx_t)(short)(ap_uint<16>)ij.range(32 * b + 15, 32 * b);
                    tjb[k * N_BLOCKS + b] = (idx_t)(short)(ap_uint<16>)ij.range(32 * b + 31, 32 * b + 16);
                }
            }
            tb_streams[k0 * FAST_TB_BEATS + i] = beats.read();
        }
    AwTi:
        for (int i = 0; i < nk * N_BLOCKS; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = LKC * N_BLOCKS max = LKC * N_BLOCKS
            tb_is[k0 * N_BLOCKS + i] = tib[i];
        }
    AwTj:
        for (int i = 0; i < nk * N_BLOCKS; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = LKC * N_BLOCKS max = LKC * N_BLOCKS
            tb_js[k0 * N_BLOCKS + i] = tjb[i];
        }
    }
}

// ------------------------------------------------------------------------------------------------------ engines
// Free-running fill (hls::task under synthesis): power-on init, then one FillIter per cycle forever. No per-call
// start / done, no loop exit, no blocking I/O, so the pipeline has no stall / enable net.
template <int B>
static void FillTask(hls::stream<scmd_t> &cmd, hls::stream<sw_t> (&qws)[2], hls::stream<ln_t> (&qls)[2],
                     hls::stream<sw_t> (&rws)[2], hls::stream<smeta_t> (&metas)[2], hls::stream<sreq_t> (&req)[2],
                     hls::stream<spkt_t> (&words)[2], hls::stream<bool> (&crd)[2], hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
    FillSt st;
#pragma HLS array_partition variable = st.dc type = complete
#pragma HLS array_partition variable = st.jpend type = complete
#pragma HLS array_partition variable = st.jpk type = complete
#pragma HLS array_partition variable = st.rs type = complete
#pragma HLS array_partition variable = st.rp1 type = complete
#pragma HLS array_partition variable = st.tk1 type = complete
#pragma HLS array_partition variable = st.ep1 type = complete
#pragma HLS array_partition variable = st.r1 type = complete
#pragma HLS array_partition variable = st.rp2 type = complete
#pragma HLS array_partition variable = st.tk2 type = complete
#pragma HLS array_partition variable = st.ep2 type = complete
#pragma HLS array_partition variable = st.r2 type = complete
#pragma HLS array_partition variable = st.qa type = complete
#pragma HLS array_partition variable = st.qb type = complete
#pragma HLS array_partition variable = st.qn0 type = complete
#pragma HLS array_partition variable = st.qn1 type = complete
#pragma HLS array_partition variable = st.qc0 type = complete
#pragma HLS array_partition variable = st.qc1 type = complete
#pragma HLS array_partition variable = st.sS type = complete
#pragma HLS array_partition variable = st.sp1 type = complete
#pragma HLS array_partition variable = st.rvS type = complete
#pragma HLS array_partition variable = st.rv1 type = complete
#pragma HLS array_partition variable = st.rvm type = complete
#pragma HLS array_partition variable = st.rvH type = complete
#pragma HLS array_partition variable = st.zm type = complete
#pragma HLS array_partition variable = st.cim type = complete
#pragma HLS array_partition variable = st.cdm type = complete
#pragma HLS array_partition variable = st.vLm type = complete
#pragma HLS array_partition variable = st.xLm type = complete
#pragma HLS array_partition variable = st.uUm type = complete
#pragma HLS array_partition variable = st.fLm type = complete
#pragma HLS array_partition variable = st.fUm type = complete
#pragma HLS array_partition variable = st.dirm type = complete
#pragma HLS array_partition variable = st.v type = complete
#pragma HLS array_partition variable = st.x type = complete
#pragma HLS array_partition variable = st.ub type = complete
#pragma HLS array_partition variable = st.yb type = complete
#pragma HLS array_partition variable = st.fI type = complete
#pragma HLS array_partition variable = st.fb type = complete
#pragma HLS array_partition variable = st.ha1 type = complete
#pragma HLS array_partition variable = st.ha2 type = complete
#pragma HLS array_partition variable = st.ce1 type = complete
#pragma HLS array_partition variable = st.ce2 type = complete
#pragma HLS array_partition variable = st.tv2 type = complete
#pragma HLS array_partition variable = st.ci1 type = complete
#pragma HLS array_partition variable = st.ci2 type = complete
#pragma HLS array_partition variable = st.dly type = complete
#pragma HLS array_partition variable = st.gc0 type = complete
#pragma HLS array_partition variable = st.gc1 type = complete
#pragma HLS array_partition variable = st.gp0 type = complete
#pragma HLS array_partition variable = st.gp1 type = complete
#pragma HLS array_partition variable = st.pwv type = complete
#pragma HLS array_partition variable = st.pws type = complete
#pragma HLS array_partition variable = st.pwa type = complete
#pragma HLS array_partition variable = st.pww type = complete
#pragma HLS array_partition variable = st.pwv0 type = complete
#pragma HLS array_partition variable = st.pwv1 type = complete
#pragma HLS array_partition variable = st.cr type = complete
#pragma HLS array_partition variable = st.pk type = complete
#pragma HLS array_partition variable = st.pkv type = complete
#pragma HLS array_partition variable = st.bt_c type = complete
#pragma HLS array_partition variable = st.bt_r type = complete
#pragma HLS array_partition variable = st.bt_rp type = complete
#pragma HLS array_partition variable = st.bt_tk type = complete
#pragma HLS array_partition variable = st.bt_ep type = complete
    FillPowerOn<B>(st);
FillLoop:
    for (;;)
    {
#ifdef CK_FRP
#pragma HLS pipeline II = 1 style = frp
#else
#pragma HLS pipeline II = 1
#endif
#pragma HLS latency max = SWGV3_FILL_LAT // swg_v3_flat: no PE staircase (swg_v2 scheduled PE k in stage k + 1)
        FillIter<B>(st, cmd, qws, qls, rws, metas, req, words, crd, jobs, done);
    }
}

// Free-running walker (hls::task): call-agnostic, serves jobs as they come; the epoch never resets.
template <int B, int S>
static void WalkTask(hls::stream<sjob_t> &jobs, hls::stream<sreq_t> &req, hls::stream<spkt_t> &words,
                     hls::stream<bool> &crd, hls::stream<sout_t> &out, hls::stream<bool> &done)
{
    WalkSt w;
    WalkPowerOn(w);
WalkLoop:
    for (;;)
    {
#ifdef CK_FRP
#pragma HLS pipeline II = 1 style = frp
#else
#pragma HLS pipeline II = 1
#endif
        WalkIter(w, jobs, req, words, crd, out, done);
    }
}

#ifdef __SYNTHESIS__
template <int B>
struct Engines
{
    static void run(int n_kb, hls::stream<scmd_t> (&cmds)[N_BLOCKS], hls::stream<sw_t> (&qws)[N_BLOCKS][2], hls::stream<ln_t> (&qls)[N_BLOCKS][2], hls::stream<sw_t> (&rws)[N_BLOCKS][2],
                    hls::stream<smeta_t> (&metas)[N_BLOCKS][2], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<bool> (&crd)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                    hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2])
    {
#pragma HLS inline
        Engines<B - 1>::run(n_kb, cmds, qws, qls, rws, metas, req, words, crd, jobs, done, outs);
        hls_thread_local hls::task fill_t(FillTask<B>, cmds[B], qws[B], qls[B], rws[B], metas[B], req[B], words[B], crd[B], jobs[B], done[B]);
        hls_thread_local hls::task walk0_t(WalkTask<B, 0>, jobs[B][0], req[B][0], words[B][0], crd[B][0], outs[B][0], done[B][0]);
        hls_thread_local hls::task walk1_t(WalkTask<B, 1>, jobs[B][1], req[B][1], words[B][1], crd[B][1], outs[B][1], done[B][1]);
    }
};
template <>
struct Engines<-1>
{
    static void run(int, hls::stream<scmd_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS][2], hls::stream<ln_t> (&)[N_BLOCKS][2],
                    hls::stream<sw_t> (&)[N_BLOCKS][2],
                    hls::stream<smeta_t> (&)[N_BLOCKS][2], hls::stream<sreq_t> (&)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&)[N_BLOCKS][2], hls::stream<bool> (&)[N_BLOCKS][2], hls::stream<sjob_t> (&)[N_BLOCKS][2],
                    hls::stream<bool> (&)[N_BLOCKS][2], hls::stream<sout_t> (&)[N_BLOCKS][2])
    {
    }
};
#endif

#ifndef __SYNTHESIS__
#include <cstdlib>
#include <cstdio>
// csim: step all engine processes iteration by iteration (they have feedback through req / done).
template <int B>
struct CsimEng
{
    static void init(FillSt (&fs)[N_BLOCKS], WalkSt (&ws)[N_BLOCKS][2], int n_kb)
    {
        CsimEng<B - 1>::init(fs, ws, n_kb);
        static bool pon = false; // the fill is powered on once; calls arm it through the call command
        if (!pon) { FillPowerOn<B>(fs[B]); pon = true; }
        static bool wpon = false; // walkers are powered on once (call-agnostic)
        if (!wpon) { WalkPowerOn(ws[B][0]); WalkPowerOn(ws[B][1]); wpon = true; }
    }
    static bool step(FillSt (&fs)[N_BLOCKS], WalkSt (&ws)[N_BLOCKS][2], hls::stream<scmd_t> (&cmds)[N_BLOCKS],
                     hls::stream<sw_t> (&qws)[N_BLOCKS][2], hls::stream<ln_t> (&qls)[N_BLOCKS][2], hls::stream<sw_t> (&rws)[N_BLOCKS][2],
                     hls::stream<smeta_t> (&metas)[N_BLOCKS][2], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                     hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<bool> (&crd)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                     hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2], unsigned &lcg)
    {
        bool any = CsimEng<B - 1>::step(fs, ws, cmds, qws, qls, rws, metas, req, words, crd, jobs, done, outs, lcg);
        lcg = lcg * 1103515245u + 12345u;
        const int jit = getenv("SHORT_JITTER") ? (lcg >> 16) % 3 : 1; // 0..2 iterations of each process per round
        for (int i = 0; i < jit; i++)
        {
            any |= FillIter<B>(fs[B], cmds[B], qws[B], qls[B], rws[B], metas[B], req[B], words[B], crd[B], jobs[B], done[B]);
            // SHORT_SLOWWALK: walkers run one round in 3 (makes the slot credit bind; exercises the handoff)
            const bool wk = !getenv("SHORT_SLOWWALK") || ((lcg >> 20) % 3 == 0);
            if (wk) any |= WalkIter(ws[B][0], jobs[B][0], req[B][0], words[B][0], crd[B][0], outs[B][0], done[B][0]);
            if (wk) any |= WalkIter(ws[B][1], jobs[B][1], req[B][1], words[B][1], crd[B][1], outs[B][1], done[B][1]);
            if (!wk) any = true;
        }
        if (jit == 0) any = true;
        return any;
    }
};
template <>
struct CsimEng<-1>
{
    static void init(FillSt (&)[N_BLOCKS], WalkSt (&)[N_BLOCKS][2], int) {}
    static bool step(FillSt (&)[N_BLOCKS], WalkSt (&)[N_BLOCKS][2], hls::stream<scmd_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS][2],
                     hls::stream<ln_t> (&)[N_BLOCKS][2], hls::stream<sw_t> (&)[N_BLOCKS][2], hls::stream<smeta_t> (&)[N_BLOCKS][2],
                     hls::stream<sreq_t> (&)[N_BLOCKS][2], hls::stream<spkt_t> (&)[N_BLOCKS][2], hls::stream<bool> (&)[N_BLOCKS][2],
                     hls::stream<sjob_t> (&)[N_BLOCKS][2], hls::stream<bool> (&)[N_BLOCKS][2],
                     hls::stream<sout_t> (&)[N_BLOCKS][2], unsigned &)
    {
        return false;
    }
};
#endif

static void ShortCore(const ap_uint<FAST_BEAT_BITS> *querys, const ap_uint<FAST_BEAT_BITS> *references, const idx_t *ql,
                      const idx_t *rl, sc_t k, idx_t *tb_is, idx_t *tb_js, ap_uint<FAST_BEAT_BITS> *tb_streams, int n_kb)
{
#pragma HLS inline off
#pragma HLS dataflow
#ifdef __SYNTHESIS__
#define SSTATIC hls_thread_local // channels of a region with hls::task
#else
#define SSTATIC static // csim: FIFOs persist across kernel calls, as the hardware FIFOs do (leftover packets!)
#endif
    SSTATIC hls::stream<scmd_t> cmds[N_BLOCKS];
    SSTATIC hls::stream<sw_t> qws[N_BLOCKS][2], rws[N_BLOCKS][2]; // per engine, per stream
    SSTATIC hls::stream<smeta_t> metas[N_BLOCKS][2];
    SSTATIC hls::stream<ln_t> qls[N_BLOCKS][2];
    SSTATIC hls::stream<ln_t> lqs;
    const int LQS_DEPTH = 2 * LKC * N_BLOCKS; // LoaderR writes a chunk of lengths ahead of LoaderQ: never blocks
    SSTATIC hls::stream<sreq_t> req[N_BLOCKS][2];
    SSTATIC hls::stream<spkt_t> words[N_BLOCKS][2];
    SSTATIC hls::stream<bool> crd[N_BLOCKS][2]; // swg_v4_ck: words-FIFO credits, walker -> fill
    SSTATIC hls::stream<sjob_t> jobs[N_BLOCKS][2];
    SSTATIC hls::stream<bool> done[N_BLOCKS][2];
    SSTATIC hls::stream<sout_t> outs[N_BLOCKS][2];
    SSTATIC hls::stream<beat_t> beats;
    SSTATIC hls::stream<sij_t> ijs;
#pragma HLS stream variable = cmds depth = 2
#pragma HLS stream variable = qws depth = 8
#pragma HLS stream variable = rws depth = 8
#pragma HLS stream variable = metas depth = 4
#pragma HLS stream variable = qls depth = 2
#pragma HLS stream variable = lqs depth = LQS_DEPTH
#pragma HLS stream variable = req depth = 2
#pragma HLS stream variable = words depth = 8
#pragma HLS stream variable = crd depth = 8
#pragma HLS stream variable = jobs depth = 4
#ifndef SWGS_DONE_DEPTH
#define SWGS_DONE_DEPTH 4
#endif
#ifndef SWGS_OUTS_DEPTH
#define SWGS_OUTS_DEPTH 32 // cosim knob: small values exercise the walker's wait-on-full (out / done)
#endif
#pragma HLS stream variable = done depth = SWGS_DONE_DEPTH
#pragma HLS stream variable = outs depth = SWGS_OUTS_DEPTH
#pragma HLS stream variable = beats depth = 32
#pragma HLS stream variable = ijs depth = 4
    LoaderR(references, ql, rl, n_kb, k, cmds, rws, metas, lqs);
    LoaderQ(querys, n_kb, lqs, qws, qls);
#ifdef __SYNTHESIS__
    Engines<N_BLOCKS - 1>::run(n_kb, cmds, qws, qls, rws, metas, req, words, crd, jobs, done, outs);
#else
    {
        static FillSt fs[N_BLOCKS];
        static WalkSt ws[N_BLOCKS][2];
        static unsigned lcg = 12345;
        CsimEng<N_BLOCKS - 1>::init(fs, ws, n_kb);
        long rounds = 0;
        while (CsimEng<N_BLOCKS - 1>::step(fs, ws, cmds, qws, qls, rws, metas, req, words, crd, jobs, done, outs, lcg))
            if (++rounds > 50000000L) { fprintf(stderr, "SHORT_CSIM_HANG\n"); break; }
        if (getenv("SHORT_CYCLES")) fprintf(stderr, "SHORT_CSIM rounds=%ld n_kb=%d ninj=%d\n", rounds, n_kb, (int)(fs[0].cs0.ninj + fs[0].cs1.ninj));
    }
#endif
    Gather(n_kb, outs, beats, ijs);
    AxiW(n_kb, beats, ijs, tb_streams, tb_is, tb_js);
#ifndef __SYNTHESIS__
    {
        // csim: every inter-process FIFO must be empty at the end of a call (except the walkers' words FIFOs, where
        // up to 8 packets of the last request legitimately remain; the epoch handles them)
        bool bad = !beats.empty() || !ijs.empty() || !lqs.empty();
        for (int b = 0; b < N_BLOCKS; b++)
        {
            bad |= !cmds[b].empty();
            for (int s = 0; s < 2; s++) bad |= !qws[b][s].empty() || !qls[b][s].empty() || !rws[b][s].empty() || !metas[b][s].empty();
            for (int s = 0; s < 2; s++) bad |= !req[b][s].empty() || !jobs[b][s].empty() || !done[b][s].empty() || !outs[b][s].empty();
        }
        if (bad) fprintf(stderr, "SHORT_FIFO_LEFTOVER call n_kb=%d\n", n_kb);
    }
#endif
}

extern "C"
{
    void seq_align_multiple_static(const ap_uint<FAST_BEAT_BITS> (&querys)[FAST_KBM * N_BLOCKS * FAST_QBEATS],
                                   const ap_uint<FAST_BEAT_BITS> (&references)[FAST_KBM * N_BLOCKS * FAST_RBEATS],
                                   idx_t (&query_lengths)[FAST_KBM * N_BLOCKS],
                                   idx_t (&reference_lengths)[FAST_KBM * N_BLOCKS],
                                   const Penalties (&penalties)[FAST_KBM * N_BLOCKS], idx_t (&tb_is)[FAST_KBM * N_BLOCKS],
                                   idx_t (&tb_js)[FAST_KBM * N_BLOCKS],
                                   ap_uint<FAST_BEAT_BITS> (&tb_streams)[FAST_KBM * FAST_TB_BEATS], int n_kb)
    {
        const int PRAGMA_QRY_DEPTH = FAST_KBM * FAST_QBEATS * N_BLOCKS;
        const int PRAGMA_REF_DEPTH = FAST_KBM * FAST_RBEATS * N_BLOCKS;
        const int PRAGMA_NKB_DEPTH = FAST_KBM * N_BLOCKS;
        const int PRAGMA_TB_DEPTH = FAST_KBM * FAST_TB_BEATS;
#pragma HLS INTERFACE m_axi port = querys bundle = gmem0 offset = slave depth = PRAGMA_QRY_DEPTH
#pragma HLS INTERFACE m_axi port = references bundle = gmem3 offset = slave depth = PRAGMA_REF_DEPTH
#pragma HLS INTERFACE m_axi port = query_lengths bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = reference_lengths bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = penalties bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = tb_is bundle = gmem2 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = tb_js bundle = gmem2 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = tb_streams bundle = gmem2 offset = slave depth = PRAGMA_TB_DEPTH
        const Penalties p0 = penalties[0];
        const int M = (int)p0.match, X = (int)p0.mismatch, O = (int)p0.open, E = (int)p0.extend;
        const int oe = O + E, slo = 2 * oe - 1;
        sc_t k;
        k.sm = (cw_t)(M < slo ? slo : M);
        k.sx = (cw_t)(X < slo ? slo : X);
        k.oe = (cw_t)oe;
        k.e = (cw_t)E;
        k.sm0 = k.sm > 0 ? k.sm : (cw_t)0;
        k.sx0 = k.sx > 0 ? k.sx : (cw_t)0;
        k.q = (cw_t)(-O);
        ShortCore(querys, references, query_lengths, reference_lengths, k, tb_is, tb_js, tb_streams, n_kb);
    }
}
