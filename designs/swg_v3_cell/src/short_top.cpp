// swg_v3_cell (designs/swg_v3_cell/NOTES.md): swg_v3_flat with the cell replaced by the ADiffPES form of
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

#ifndef SWGV2_VW
#define SWGV2_VW 5   // V, U: [open + extend, max(match, mismatch) - (open + extend)]
#endif
#ifndef SWGV2_ABW
#define SWGV2_ABW 3  // a, b saturated at -open + 1
#endif
#define SWGV2_HB 11
#ifndef SWGV3_FILL_LAT
#define SWGV3_FILL_LAT 2 // FillLoop iteration latency bound (the BRAM read for the walker needs 2)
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
// sm0 / sx0 = max(match, 0) / max(mismatch, 0): s' where Hd = 0 (row 0, column 0); q = -open (extend iff z - ci <= q)
struct sc_t { cw_t sm, sx, sm0, sx0, oe, e, q; };

// ------------------------------------------------------------------------------------------------------ fill
// swg_v2 (notes/swg_v2/NOTES.md, gate-0 model notes/swg_v2/model_swg2.py): single-stream free-running fill on the
// SW-short structure (dphls_sw_short), no C-slow. Pairs alternate the two pointer-store sets (pair p -> set p & 1 =
// walker p & 1 = Gather's kb & 1, = the per-stream loader FIFOs [p & 1]); each set has NSLOT slots (slot (p >> 1) & 3),
// credit <= NSLOT - 1 outstanding pairs per set before an injection.
// Cell (relative to Hd = H(i-1, j-1), a monotone shift): own hh = H(i, j-1) (11 b), V = H(i,j-1) - H(i-1,j-1) and
// a = H(i,j-1) - I(i,j-1) (saturated at -open + 1); from the PE above U = H(i-1,j) - H(i-1,j-1), b = H(i-1,j) - D(i-1,j).
// Boundaries: column -1 V = 0, a = sat (I = NINF); row -1 U = 0, b = sat (D = NINF). Clamp iff hh < V - mx (only hh < 16).
// Max cell: column carry one iteration behind the cells + one bottom tracker (min row, then min column on ties).
#define NSLOT 4
#define SDEPTH (NSLOT * SL)
#define JX 4                // extra eop delay after the last PE before the job (bottom tracker latch is ready by then)
#define EPN (SPE + JX)
typedef ap_uint<24> cnt_t;   // pairs per engine per call (n_kb)
struct scmd_t { cnt_t n; sc_t k; }; // per-call command to the free-running fill (LoaderR, one per engine per call)
typedef ap_uint<SL_LOG + 1> col_t;
typedef ap_uint<4 * SG> dly_t;      // per-row deskew line, 4 b per cycle, up to 31 cycles
typedef ap_uint<2> slot_t;

// One local-affine cell, ADiffPES form (swg_short3cs_a Cell; stock DP-HLS local_affine semantics, tools/swg_ref.py),
// relative to Hd = H(i-1, j-1): vL = H(i,j-1) - Hd, xL = I(i,j) - H(i,j-1) (oe = open, else extend), fL = I(i,j) extends;
// uU = H(i-1,j) - Hd, yU = D(i,j) - H(i-1,j), fU = D(i,j) extends; sp = max(s, -Hd) (clamp folded in, ties as stock:
// a clamped cell is DIAG). Outputs: z = H(i,j) - Hd, v' = z - uU, u' = z - vL, x' / y' / fI' / fD' for the next cells.
static inline void CellV3(const c6_t sp, const vd_t vL, const vd_t xL, const bool fL, const vd_t uU, const vd_t yU,
                          const bool fU, const sc_t &k, vd_t &v_out, vd_t &x_out, bool &fI_out, vd_t &u_out,
                          vd_t &y_out, bool &fD_out, tbp_t &tbp)
{
#pragma HLS inline
    const c6_t ci = (c6_t)vL + (c6_t)xL;
    const c6_t cd = (c6_t)uU + (c6_t)yU;
    const bool to_left = (ci >= cd) && (ci >= sp);
    const bool to_up = !to_left && (cd >= sp);
    const c6_t z = to_left ? ci : (to_up ? cd : sp);
    v_out = (vd_t)(z - (c6_t)uU);
    u_out = (vd_t)(z - (c6_t)vL);
    const c7_t di = (c7_t)z - (c7_t)ci;
    const c7_t dd = (c7_t)z - (c7_t)cd;
#if MUT == 18
    fI_out = di < (c7_t)k.q;                            // MUT18: open/extend tie flipped (stock: ties extend)
#else
    fI_out = di <= (c7_t)k.q;                           // extend iff H - I <= -open (ties extend)
#endif
    fD_out = dd <= (c7_t)k.q;
    x_out = fI_out ? (vd_t)((c7_t)k.e - di) : (vd_t)k.oe;
    y_out = fD_out ? (vd_t)((c7_t)k.e - dd) : (vd_t)k.oe;
    const ap_uint<2> dir = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
    tbp = (tbp_t)dir | (fL ? (tbp_t)4 : (tbp_t)0) | (fU ? (tbp_t)8 : (tbp_t)0);
}

// s' for a cell: Hd = 0 (row 0 / column 0) -> max(s, 0); else max(s, -min(Hd, 31)) (exact: s >= 2 (open + extend) - 1
// >= -31 under the admission, so Hd > 31 never clamps)
static inline c6_t SPrime(const char_t q, const char_t r, const bool hd0, const h_t hd, const sc_t &k)
{
#pragma HLS inline
    const bool eq = q == r;
#if MUT == 17
    return eq ? (c6_t)k.sm : (c6_t)k.sx;                // MUT17: no clamp
#else
    if (hd0) return eq ? (c6_t)k.sm0 : (c6_t)k.sx0;
    const c6_t s = eq ? (c6_t)k.sm : (c6_t)k.sx;
    const c6_t nh = (hd >> 5) != 0 ? (c6_t)-31 : (c6_t)(-(c6_t)(ap_uint<5>)hd.range(4, 0));
    return s > nh ? s : nh;
#endif
}

struct FillSt
{
    cnt_t n, ninj, ndone;
    bool alive, more;
    sc_t k;
    bool jpend;              // pending walker job (retried every cycle, lossless)
    ap_uint<1> jset;
    sjob_t jpk;
    bool drop;               // sticky: some jobs write_nb failed (never expected; tb_i bit 15 to the host)
    col_t col;               // column of the current pair, SL = between pairs
    ap_uint<1> cset;         // set (= loader stream) of the current pair
    ln_t lq, lr;
    bool have_meta;
    smeta_t m;
    sw_t rw, qw;
    ap_uint<7> qleft;
    ap_uint<10> qcnt;
    bool qfull, hq;
    ln_t qlq;
    ap_uint<1> qsel;         // set (= loader stream) of the pair being staged
    ap_uint<3> dc[2], ic[2]; // done / injected pairs per set, mod 8
    ap_uint<1> sel;          // set of the next injection
    sreq_t rs[2];
    slot_t esl0, esl1;       // eop latch per set: slot of the pair whose eop column entered
    ap_uint<1> jsel;
    bool rpb, tkb, epb;      // bottom tracker inputs (PE SPE-1's flags, one iteration later)
    h_t bb;
    rowi_t bi, fbi;
    colj_t bj, bc, fbj;
#ifndef __SYNTHESIS__
    long ep0, ep1; int elr0, elr1; // csim: pair index (within the call) / Lr latched at eop, per set
#endif
    char_t q_cur[SPE], q_next[SPE], q_ch[SPE], lref[SPE];
    bool rp[SPE], tk[SPE];
    bool ep[EPN];
    vd_t V[SPE], ub[SPE], X[SPE], yb[SPE];
    bool fI[SPE], fdb[SPE];
    c6_t sp[SPE];             // s' of the PE's next cell (precomputed one iteration ahead; PE 0 computes its own)
    h_t hh[SPE];
    h_t cm[SPE + 1];
    rowi_t ci[SPE + 1];
    bool rv_ch[SPE], rv_next[SPE], rv_cur[SPE], rvd[SPE];
    dly_t dly[SPE];
    ap_uint<SL_LOG> gcol[SNBK];
    ap_uint<3> gpc[SNBK];    // pair counter at the bank's top row: bit 0 = set, bits 2:1 = slot
};

#ifndef __SYNTHESIS__
template <int B>
static void FillPoison(FillSt &st);
#endif

template <int B>
static bool FillIter(FillSt &st, hls::stream<scmd_t> &cmd, hls::stream<sw_t> (&qws)[2], hls::stream<ln_t> (&qls)[2],
                     hls::stream<sw_t> (&rws)[2], hls::stream<smeta_t> (&metas)[2], hls::stream<sreq_t> (&req)[2],
                     hls::stream<spkt_t> (&words)[2], hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
#pragma HLS inline
    static bw_t mem[2][SNBK][SDEPTH];
#pragma HLS array_partition variable = mem type = complete dim = 1
#pragma HLS array_partition variable = mem type = complete dim = 2
#pragma HLS bind_storage variable = mem type = ram_s2p impl = bram
#pragma HLS dependence variable = mem type = inter false
#pragma HLS dependence variable = mem type = intra false
#ifndef __SYNTHESIS__
    static int wc[2][NSLOT]; // csim store-completeness: valid words stored per (set, slot) since the pair's token
#endif
    const sc_t &k = st.k;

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
            for (int s = 0; s < 2; s++) for (int t = 0; t < NSLOT; t++) wc[s][t] = 0;
            st.ep0 = -1; st.ep1 = -1;
#endif
            // idle: every pair of the previous call is done, only invalid columns in the array, staging stopped
            st.n = c.n; st.k = c.k; st.ninj = 0; st.ndone = 0; st.more = c.n > 0; alive_n = c.n > 0;
            st.dc[0] = 0; st.dc[1] = 0; st.ic[0] = 0; st.ic[1] = 0; st.sel = 0; st.jsel = 0;
            st.qsel = 0; st.qcnt = 0; st.qleft = 0; st.qfull = false; st.hq = false;
            for (int s = 0; s < 2; s++) st.rs[s].c = -1;
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                st.gpc[g] = 7; // first token -> pair counter 0 (set 0, slot 0)
            }
        }
        st.alive = alive_n;
    }

    // ---- pending walker job (write_nb, retried; a failure sets the sticky drop flag)
    if (st.jpend)
    {
        sjob_t j = st.jpk;
        j.dr = st.drop;
        bool ok;
#ifndef __SYNTHESIS__
        static bool mfail = true;
        const bool inj = (MUT == 12) && mfail;
        mfail = !mfail;
        if (inj) ok = false;
        else if (st.jset == 0) ok = jobs[0].size() < 4 && jobs[0].write_nb(j); // hardware depth 4
        else ok = jobs[1].size() < 4 && jobs[1].write_nb(j);
#else
        if (st.jset == 0) ok = jobs[0].write_nb(j);
        else ok = jobs[1].write_nb(j);
#endif
        if (ok) st.jpend = false;
        else st.drop = true;
    }

    // ---- column source
    bool in_vld = false, in_tok = false, in_eop = false;
    char_t in_r = 0;
    if (!st.have_meta && st.more)
    {
        smeta_t m;
        const bool gm = st.sel ? metas[1].read_nb(m) : metas[0].read_nb(m);
        if (gm) { st.m = m; st.have_meta = true; }
    }
    const ap_uint<3> outst = (ap_uint<3>)(st.ic[st.sel] - st.dc[st.sel]);
#if MUT == 4
    const bool credit = outst <= NSLOT;     // MUT4: credit one pair short (slot overrun)
#else
    const bool credit = outst <= NSLOT - 1;
#endif
    if (st.col[SL_LOG])
    {
        if (st.have_meta && st.qfull && credit)
        {
            sw_t w;
            const bool gr = st.sel ? rws[1].read_nb(w) : rws[0].read_nb(w);
            if (gr)
            {
                st.rw = w; st.lq = st.m.lq; st.lr = st.m.lr; st.have_meta = false;
                in_tok = true; in_vld = true; in_r = (char_t)w.range(1, 0);
                st.col = 1; st.cset = st.sel; st.ic[st.sel]++;
                st.sel = ~st.sel;
                st.more = (st.ninj + 1) < st.n;
                st.ninj++;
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
            if (((blcg >> 16) % 5) == 0) ok = false; // csim: a column bubble
        }
#endif
        if (ok && st.col.range(5, 0) == 0)
        {
            sw_t w;
            ok = st.cset ? rws[1].read_nb(w) : rws[0].read_nb(w);
            if (ok) st.rw = w;
        }
        if (ok)
        {
            const ap_uint<6> o = st.col.range(5, 0);
            in_r = (char_t)st.rw.range(2 * o + 1, 2 * o);
            in_vld = st.col < st.lr;
            in_eop = (st.col == SL - 1);
            st.col++;
            if (in_eop)
            {
                const ap_uint<24> p = st.ninj - 1;
#if MUT == 9
                const slot_t sl = (slot_t)p.range(1, 0); // MUT9: wrong store slot handed to the walker
#else
                const slot_t sl = (slot_t)p.range(2, 1);
#endif
                if (p[0] == 0) st.esl0 = sl;
                else st.esl1 = sl;
#ifndef __SYNTHESIS__
                if (p[0] == 0) { st.ep0 = (long)p; st.elr0 = st.lr; }
                else { st.ep1 = (long)p; st.elr1 = st.lr; }
#endif
            }
        }
    }

    // ---- walker job: the pair's eop has left the array (all its pointer columns stored, max cell latched)
    if (st.ep[EPN - 1])
    {
        sjob_t j;
        j.slot = st.jsel == 0 ? st.esl0 : st.esl1;
        j.bi = st.fbi; j.bj = st.fbj; j.dr = false;
#ifndef __SYNTHESIS__
        {
            const int elr = st.jsel == 0 ? st.elr0 : st.elr1;
            const long pi = st.jsel == 0 ? st.ep0 : st.ep1;
            if (pi >= 0 && wc[st.jsel][j.slot] != SNBK * elr)
                fprintf(stderr, "SWG_STORE_LATE engine %d set %d pair %ld stored %d of %d words at job issue\n", B,
                        (int)st.jsel, pi, wc[st.jsel][j.slot], SNBK * elr);
            if (st.jpend) fprintf(stderr, "SWG_JOB_OVERRUN engine %d pair %ld\n", B, pi);
        }
#endif
        st.jpk = j;
        st.jset = st.jsel;
        st.jsel = ~st.jsel;
        st.jpend = true;
    }

    // ---- bottom tracker (registered column carry out of PE SPE-1 and its flags): min row, then min column on ties
    {
        const bool tkp = st.tkb;
        const colj_t col = tkp ? (colj_t)0 : (colj_t)(st.bc + 1);
        const h_t c = st.cm[SPE];
        const rowi_t r = st.ci[SPE];
#if MUT == 19
        const bool take = st.rpb && (tkp || c > st.bb); // MUT19: ties keep the first column, not the min row
#else
        const bool take = st.rpb && (tkp || c > st.bb || (c == st.bb && r < st.bi));
#endif
        const h_t nb = take ? c : st.bb;
        const rowi_t ni = take ? r : st.bi;
        const colj_t nj = take ? col : st.bj;
        st.bb = nb; st.bi = ni; st.bj = nj;
        if (st.rpb) st.bc = col;
        if (st.epb) { st.fbi = ni; st.fbj = nj; }
        st.rpb = st.rp[SPE - 1]; st.tkb = st.tk[SPE - 1]; st.epb = st.ep[SPE - 1];
    }

    // ---- array step: shift, then the cells see the entering column at PE 0 in this iteration
    for (int i = EPN - 1; i > 0; i--)
    {
#pragma HLS unroll
        st.ep[i] = st.ep[i - 1];
    }
    st.ep[0] = in_eop;
    for (int i = SPE - 1; i > 0; i--)
    {
#pragma HLS unroll
        st.rp[i] = st.rp[i - 1];
        st.lref[i] = st.lref[i - 1];
        st.tk[i] = st.tk[i - 1];
    }
    st.rp[0] = in_vld;
    st.lref[0] = in_r;
    st.tk[0] = in_tok;
    if (in_tok)
    {
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            st.q_next[i] = st.q_ch[i];
            st.rv_next[i] = st.rv_ch[i];
        }
        st.qcnt = 0; st.qfull = false; st.hq = false; st.qsel = st.sel; // the next pair to stage = next injection
    }
    // column carry stage (one iteration behind the cells; registered hh / rvd)
    h_t cmn[SPE + 1];
    rowi_t cin_[SPE + 1];
#pragma HLS array_partition variable = cmn type = complete
#pragma HLS array_partition variable = cin_ type = complete
    cmn[0] = st.cm[0]; cin_[0] = st.ci[0];
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
#if MUT == 20
        const bool ctake = (i == 0) || (st.rvd[i] && st.hh[i] >= st.cm[i]); // MUT20: non-strict carry (max row on ties)
#elif MUT == 21
        const bool ctake = (i == 0) || st.hh[i] > st.cm[i];                 // MUT21: rows >= Lq not masked
#else
        const bool ctake = (i == 0) || (st.rvd[i] && st.hh[i] > st.cm[i]);
#endif
        cmn[i + 1] = ctake ? st.hh[i] : st.cm[i];
        cin_[i + 1] = ctake ? (rowi_t)i : st.ci[i];
    }
    tbp_t tb[SPE];
    vd_t uin[SPE], yin[SPE];
    bool fdin[SPE];
    h_t hold[SPE];
#pragma HLS array_partition variable = tb type = complete
#pragma HLS array_partition variable = uin type = complete
#pragma HLS array_partition variable = yin type = complete
#pragma HLS array_partition variable = fdin type = complete
#pragma HLS array_partition variable = hold type = complete
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        uin[i] = (i == 0) ? (vd_t)0 : st.ub[i];            // row -1: H = 0 -> U = 0
        yin[i] = (i == 0) ? (vd_t)k.oe : st.yb[i];         // row -1: D = NINF -> D(0, j) opens
        fdin[i] = (i == 0) ? false : st.fdb[i];
        hold[i] = st.hh[i];                                // H(i, j-1) before this iteration's update (s' of PE i+1)
    }
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        const char_t qe = st.tk[i] ? st.q_next[i] : st.q_cur[i];
        const bool rve = st.tk[i] ? st.rv_next[i] : st.rv_cur[i];
        if (st.tk[i]) { st.q_cur[i] = st.q_next[i]; st.rv_cur[i] = st.rv_next[i]; }
#if MUT == 1
        const vd_t vin = st.V[i]; const vd_t xin = st.X[i]; const bool fin = st.fI[i]; const h_t hin = st.hh[i]; // MUT1: no pair-boundary reset
#else
        const vd_t vin = st.tk[i] ? (vd_t)0 : st.V[i];          // column -1: H = 0 -> V = 0
        const vd_t xin = st.tk[i] ? (vd_t)k.oe : st.X[i];      // column -1: I = NINF -> I(i, 0) opens
        const bool fin = st.tk[i] ? false : st.fI[i];
        const h_t hin = st.tk[i] ? (h_t)0 : st.hh[i];
#endif
        const c6_t spi = (i == 0) ? SPrime(qe, st.lref[0], true, (h_t)0, k) : st.sp[i];
        vd_t vn, xn, un, yn;
        bool fn, fdn;
        CellV3(spi, vin, xin, fin, uin[i], yin[i], fdin[i], k, vn, xn, fn, un, yn, fdn, tb[i]);
        const h_t hn = (h_t)(hin + (h_t)(ap_int<SWGV2_HB + 1>)un);
#if MUT == 8
        st.V[i] = vn; st.X[i] = xn; st.fI[i] = fn; st.hh[i] = hn; // MUT8: the left state also takes bubble cells
#else
        if (st.rp[i]) { st.V[i] = vn; st.X[i] = xn; st.fI[i] = fn; st.hh[i] = hn; }
#endif
        if (i + 1 < SPE) { st.ub[i + 1] = un; st.yb[i + 1] = yn; st.fdb[i + 1] = fdn; }
        st.rvd[i] = rve;
    }
    for (int i = 0; i <= SPE; i++)
    {
#pragma HLS unroll
        st.cm[i] = cmn[i]; st.ci[i] = cin_[i];
    }
    // s' of each PE's next cell: that cell is the one PE i-1 holds now (reference lref[i-1], token tk[i-1]); its
    // Hd = H(i-1, j) = PE i-1's H before this iteration's update (bubbles hold H, so it is the last valid column)
    for (int i = 1; i < SPE; i++)
    {
#pragma HLS unroll
        const bool tkn = st.tk[i - 1];
        const char_t qn = tkn ? st.q_next[i] : st.q_cur[i];
        st.sp[i] = SPrime(qn, st.lref[i - 1], tkn, hold[i - 1], k);
    }

    // ---- query staging (next pair, from its loader stream), one base per cycle from the injection on
    if (!st.qfull && st.more)
    {
        if (!st.hq)
        {
            ln_t l;
            const bool gl = st.qsel ? qls[1].read_nb(l) : qls[0].read_nb(l);
            if (gl) { st.qlq = l; st.hq = true; }
        }
        if (st.qleft == 0 && st.hq)
        {
            sw_t w;
            const bool gq = st.qsel ? qws[1].read_nb(w) : qws[0].read_nb(w);
            if (gq) { st.qw = w; st.qleft = 64; }
        }
        if (st.qleft > 0)
        {
            for (int i = 0; i < SPE - 1; i++)
            {
#pragma HLS unroll
                st.q_ch[i] = st.q_ch[i + 1];
                st.rv_ch[i] = st.rv_ch[i + 1];
            }
            st.q_ch[SPE - 1] = (char_t)st.qw.range(1, 0);
            st.rv_ch[SPE - 1] = st.qcnt < st.qlq;
            st.qw >>= 2;
            st.qleft--;
            st.qfull = (st.qcnt == SPE - 1);
            st.qcnt++;
        }
    }

    // ---- deskew + store (row 32g + r delayed by 31 - r), address {slot, column} in set pc[0]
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
            const int D = SG - 1 - r;
            w.range(4 * r + 3, 4 * r) = (D == 0) ? tb[i] : (tbp_t)st.dly[i].range(4 * D + 3, 4 * D);
        }
        if (st.rp[top])
        {
            ap_uint<SL_LOG> c = st.gcol[g];
            ap_uint<3> pc = st.gpc[g];
            if (st.tk[top]) { c = 0; pc++; }
            const slot_t sl = (slot_t)pc.range(2, 1);
            const ap_uint<SL_LOG + 2> ad = ((ap_uint<SL_LOG + 2>)sl << SL_LOG) | (ap_uint<SL_LOG + 2>)c;
            if (pc[0] == 0) mem[0][g][ad] = w;
            else mem[1][g][ad] = w;
            st.gcol[g] = c + 1;
            st.gpc[g] = pc;
#ifndef __SYNTHESIS__
            if (st.tk[top] && g == 0) wc[pc[0]][sl] = 0;
            wc[pc[0]][sl]++;
#endif
        }
    }

    // ---- walker column reads (one per set per cycle)
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        if (st.rs[s].c >= 0)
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
            if (words[s].size() >= 8) continue; // csim: emulate the hardware FIFO depth (8)
#endif
            if (words[s].write_nb(p)) st.rs[s].c--;
        }
    }
    return st.alive;
}

#ifndef __SYNTHESIS__
// csim: poison every register that is not control (don't-care until a valid column / token reaches it). Called at
// power-on and at every call arm: in hardware these hold whatever the previous call left.
template <class T> static inline void PZc(T &x, unsigned &l) { l = l * 1103515245u + 12345u; x = (T)(l >> 7); }
static inline void PZc(bool &x, unsigned &l) { l = l * 1103515245u + 12345u; x = (l >> 13) & 1; }
template <int B>
static void FillPoison(FillSt &st)
{
    static unsigned l = 4242u + B;
    for (int i = 0; i < SPE; i++)
    {
        PZc(st.q_cur[i], l); PZc(st.q_next[i], l); PZc(st.lref[i], l); PZc(st.V[i], l); PZc(st.ub[i], l);
        PZc(st.X[i], l); PZc(st.yb[i], l); PZc(st.fI[i], l); PZc(st.fdb[i], l); PZc(st.sp[i], l); PZc(st.hh[i], l); PZc(st.rv_cur[i], l); PZc(st.rv_next[i], l); PZc(st.rvd[i], l);
        unsigned r[4];
        for (int t = 0; t < 4; t++) PZc(r[t], l);
        st.dly[i] = 0;
        for (int t = 0; t < 4; t++) st.dly[i] = (st.dly[i] << 32) | r[t];
    }
    for (int i = 0; i <= SPE; i++) { PZc(st.cm[i], l); PZc(st.ci[i], l); }
    for (int g = 0; g < SNBK; g++) PZc(st.gcol[g], l);
    PZc(st.bb, l); PZc(st.bi, l); PZc(st.bj, l); PZc(st.bc, l); PZc(st.fbi, l); PZc(st.fbj, l);
    PZc(st.esl0, l); PZc(st.esl1, l);
    PZc(st.k.sm, l); PZc(st.k.sx, l); PZc(st.k.oe, l); PZc(st.k.e, l); PZc(st.k.sm0, l); PZc(st.k.sx0, l); PZc(st.k.q, l);
}
#endif

// Power-on state (once; a call arms through the call command). Only control is reset.
template <int B>
static void FillPowerOn(FillSt &st)
{
#pragma HLS inline
    st.n = 0; st.ninj = 0; st.ndone = 0; st.alive = false; st.more = false; st.col = SL; st.cset = 0;
    st.lq = 0; st.lr = 0; st.have_meta = false; st.m.lq = 0; st.m.lr = 0;
    st.rw = 0; st.qw = 0; st.qleft = 0; st.qcnt = 0; st.qfull = false; st.hq = false; st.qlq = 0; st.qsel = 0;
    st.sel = 0; st.jsel = 0; st.jpend = false; st.jset = 0; st.drop = false;
    st.jpk.bi = 0; st.jpk.bj = 0; st.jpk.slot = 0; st.jpk.dr = false;
    st.rpb = false; st.tkb = false; st.epb = false;
    for (int s = 0; s < 2; s++)
    {
        st.dc[s] = 0; st.ic[s] = 0;
        st.rs[s].g = 0; st.rs[s].c = -1; st.rs[s].slot = 0; st.rs[s].ep = 0;
    }
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        st.rp[i] = false; st.tk[i] = false;
    }
    for (int i = 0; i < EPN; i++)
    {
#pragma HLS unroll
        st.ep[i] = false;
    }
    for (int g = 0; g < SNBK; g++)
    {
#pragma HLS unroll
        st.gpc[g] = 7;
    }
#ifndef __SYNTHESIS__
    st.ep0 = -1; st.ep1 = -1; st.elr0 = 0; st.elr1 = 0;
    for (int i = 0; i < SPE; i++) { st.q_ch[i] = (i * 7 + B) & 3; st.rv_ch[i] = (i + B) & 1; }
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
                     hls::stream<sout_t> &out, hls::stream<bool> &done)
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
#if MUT == 6
            if (words.read_nb(k)) // MUT6: no epoch check (stale packets accepted)
#else
            if (words.read_nb(k) && k.ep == w.ep)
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
                     hls::stream<spkt_t> (&words)[2], hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
    FillSt st;
#pragma HLS array_partition variable = st.dc type = complete
#pragma HLS array_partition variable = st.ic type = complete
#pragma HLS array_partition variable = st.rs type = complete
#pragma HLS array_partition variable = st.q_cur type = complete
#pragma HLS array_partition variable = st.q_next type = complete
#pragma HLS array_partition variable = st.q_ch type = complete
#pragma HLS array_partition variable = st.lref type = complete
#pragma HLS array_partition variable = st.rp type = complete
#pragma HLS array_partition variable = st.tk type = complete
#pragma HLS array_partition variable = st.ep type = complete
#pragma HLS array_partition variable = st.V type = complete
#pragma HLS array_partition variable = st.ub type = complete
#pragma HLS array_partition variable = st.X type = complete
#pragma HLS array_partition variable = st.yb type = complete
#pragma HLS array_partition variable = st.fI type = complete
#pragma HLS array_partition variable = st.fdb type = complete
#pragma HLS array_partition variable = st.sp type = complete
#pragma HLS array_partition variable = st.hh type = complete
#pragma HLS array_partition variable = st.cm type = complete
#pragma HLS array_partition variable = st.ci type = complete
#pragma HLS array_partition variable = st.rv_ch type = complete
#pragma HLS array_partition variable = st.rv_next type = complete
#pragma HLS array_partition variable = st.rv_cur type = complete
#pragma HLS array_partition variable = st.rvd type = complete
#pragma HLS array_partition variable = st.dly type = complete
#pragma HLS array_partition variable = st.gcol type = complete
#pragma HLS array_partition variable = st.gpc type = complete
    FillPowerOn<B>(st);
FillLoop:
    for (;;)
    {
#pragma HLS pipeline II = 1
#pragma HLS latency max = SWGV3_FILL_LAT // swg_v3_flat: no PE staircase (swg_v2 scheduled PE k in stage k + 1)
        FillIter<B>(st, cmd, qws, qls, rws, metas, req, words, jobs, done);
    }
}

// Free-running walker (hls::task): call-agnostic, serves jobs as they come; the epoch never resets.
template <int B, int S>
static void WalkTask(hls::stream<sjob_t> &jobs, hls::stream<sreq_t> &req, hls::stream<spkt_t> &words,
                     hls::stream<sout_t> &out, hls::stream<bool> &done)
{
    WalkSt w;
    WalkPowerOn(w);
WalkLoop:
    for (;;)
    {
#pragma HLS pipeline II = 1
        WalkIter(w, jobs, req, words, out, done);
    }
}

#ifdef __SYNTHESIS__
template <int B>
struct Engines
{
    static void run(int n_kb, hls::stream<scmd_t> (&cmds)[N_BLOCKS], hls::stream<sw_t> (&qws)[N_BLOCKS][2], hls::stream<ln_t> (&qls)[N_BLOCKS][2], hls::stream<sw_t> (&rws)[N_BLOCKS][2],
                    hls::stream<smeta_t> (&metas)[N_BLOCKS][2], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                    hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2])
    {
#pragma HLS inline
        Engines<B - 1>::run(n_kb, cmds, qws, qls, rws, metas, req, words, jobs, done, outs);
        hls_thread_local hls::task fill_t(FillTask<B>, cmds[B], qws[B], qls[B], rws[B], metas[B], req[B], words[B], jobs[B], done[B]);
        hls_thread_local hls::task walk0_t(WalkTask<B, 0>, jobs[B][0], req[B][0], words[B][0], outs[B][0], done[B][0]);
        hls_thread_local hls::task walk1_t(WalkTask<B, 1>, jobs[B][1], req[B][1], words[B][1], outs[B][1], done[B][1]);
    }
};
template <>
struct Engines<-1>
{
    static void run(int, hls::stream<scmd_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS][2], hls::stream<ln_t> (&)[N_BLOCKS][2],
                    hls::stream<sw_t> (&)[N_BLOCKS][2],
                    hls::stream<smeta_t> (&)[N_BLOCKS][2], hls::stream<sreq_t> (&)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&)[N_BLOCKS][2], hls::stream<sjob_t> (&)[N_BLOCKS][2],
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
                     hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                     hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2], unsigned &lcg)
    {
        bool any = CsimEng<B - 1>::step(fs, ws, cmds, qws, qls, rws, metas, req, words, jobs, done, outs, lcg);
        lcg = lcg * 1103515245u + 12345u;
        const int jit = getenv("SHORT_JITTER") ? (lcg >> 16) % 3 : 1; // 0..2 iterations of each process per round
        for (int i = 0; i < jit; i++)
        {
            any |= FillIter<B>(fs[B], cmds[B], qws[B], qls[B], rws[B], metas[B], req[B], words[B], jobs[B], done[B]);
            // SHORT_SLOWWALK: walkers run one round in 3 (makes the slot credit bind; exercises the handoff)
            const bool wk = !getenv("SHORT_SLOWWALK") || ((lcg >> 20) % 3 == 0);
            if (wk) any |= WalkIter(ws[B][0], jobs[B][0], req[B][0], words[B][0], outs[B][0], done[B][0]);
            if (wk) any |= WalkIter(ws[B][1], jobs[B][1], req[B][1], words[B][1], outs[B][1], done[B][1]);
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
                     hls::stream<sreq_t> (&)[N_BLOCKS][2], hls::stream<spkt_t> (&)[N_BLOCKS][2],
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
    Engines<N_BLOCKS - 1>::run(n_kb, cmds, qws, qls, rws, metas, req, words, jobs, done, outs);
#else
    {
        static FillSt fs[N_BLOCKS];
        static WalkSt ws[N_BLOCKS][2];
        static unsigned lcg = 12345;
        CsimEng<N_BLOCKS - 1>::init(fs, ws, n_kb);
        long rounds = 0;
        while (CsimEng<N_BLOCKS - 1>::step(fs, ws, cmds, qws, qls, rws, metas, req, words, jobs, done, outs, lcg))
            if (++rounds > 50000000L) { fprintf(stderr, "SHORT_CSIM_HANG\n"); break; }
        if (getenv("SHORT_CYCLES")) fprintf(stderr, "SHORT_CSIM rounds=%ld n_kb=%d ninj=%d\n", rounds, n_kb, (int)fs[0].ninj);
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
