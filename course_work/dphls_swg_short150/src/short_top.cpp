// dphls_swg_short150 (notes/short150/NOTES.md; copy of dphls_swg_short3cs_a with the lengths decoupled). Base: dphls_swg_short (notes/swg_short/NOTES.md): SWG-short = DP-HLS local affine (Smith-Waterman-Gotoh, tools/swg_ref.py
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
// short150 (notes/short150/NOTES.md): three lengths decoupled.
//   MAX_QUERY_LENGTH / MAX_REFERENCE_LENGTH = I/O layout length (host / tb byte stride, 64-base beats), e.g. 192
//   PE_NUM (SPE) = array size = longest query (multiple of 32: 32-row store banks), e.g. 160
//   SHORT_SL (SL) = slot length in columns = longest reference = stream cycles per pair (default PE_NUM), <= 2^SL_LOG
//   SL_LOG = store column address width (power-of-two address space per slot; BRAM depth is unchanged)
#define SPE PE_NUM
#ifndef SHORT_SL
#define SHORT_SL PE_NUM
#endif
#define SL SHORT_SL
#define SG 32
#define SNBK (SPE / SG)
static_assert(SPE <= MAX_QUERY_LENGTH, "short150: PE_NUM must be <= MAX_QUERY_LENGTH (I/O layout)");
static_assert(SL <= MAX_REFERENCE_LENGTH, "short150: SHORT_SL must be <= MAX_REFERENCE_LENGTH (I/O layout)");
static_assert(SPE % SG == 0 && SNBK <= 16, "short150: PE_NUM must be a multiple of 32, <= 512");
static_assert(MAX_QUERY_LENGTH % 64 == 0 && MAX_REFERENCE_LENGTH % 64 == 0, "short150: 64-base I/O words");
#define SL_LOG (SL <= 128 ? 7 : SL <= 256 ? 8 : 9)
#define SLA (1 << SL_LOG)                                   // address space per slot (>= SL)
static_assert(SL <= SLA && SL >= 64, "short150: slot length");
static_assert((SL + 63) / 64 == MAX_REFERENCE_LENGTH / 64, "short150: LoaderR sends MAX_REFERENCE_LENGTH/64 words per pair; the fill reads ceil(SL/64)");
static_assert((SPE + 63) / 64 == MAX_QUERY_LENGTH / 64, "short150: LoaderQ sends MAX_QUERY_LENGTH/64 words per pair; the fill uses ceil(SPE/64)");
static_assert(SPE <= SL, "short150: the scanner (SPE stream cycles after an eop) must end before the stream's next eop");
#define PE_LOG (SPE <= 64 ? 6 : SPE <= 128 ? 7 : SPE <= 256 ? 8 : 9)
#define RPB FAST_TB_ROWS_PER_BEAT
#define CPW 16                                              // path codes (4 b) per 64-bit word
#define PW ((MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) / CPW) // path words kept per pair (= 2L codes, the oracle cap)
#define WPB (RPB >= CPW ? RPB / CPW : 1)                    // path words per output beat

#define AW 5
#define HWB 11
typedef ap_int<AW> adiff_t;
typedef ap_int<AW + 1> adiff_s_t;
typedef ap_int<AW + 2> adiff_w_t;
typedef ap_int<HWB> h_t;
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
// run-time scoring: match, mismatch (both clamped at s_lo), per-step extension (= extend), open + extend, s_lo =
// 2 (open + extend) - 1, -s_lo, -open
struct sc_t { adiff_s_t sm, sx, op, oe, slo, nslo; adiff_w_t q; };

// ADiffPES (affdiff.h), plain form: tie order and strictness as LocalAffine::PE::Compute.
static inline void Cell(const adiff_s_t s, const adiff_t vL, const adiff_t xL, const bool fL, const adiff_t uU,
                        const adiff_t yU, const bool fU, const sc_t &k, adiff_t &v_out, adiff_t &x_out, bool &fI_out,
                        adiff_t &u_out, adiff_t &y_out, bool &fD_out, tbp_t &tbp, adiff_s_t &z_out)
{
#pragma HLS inline
    const adiff_s_t ci = (adiff_s_t)vL + (adiff_s_t)xL;
    const adiff_s_t cd = (adiff_s_t)uU + (adiff_s_t)yU;
    const bool to_left = (ci >= cd) && (ci >= s);
    const bool to_up = !to_left && (cd >= s);
    const adiff_s_t z = to_left ? ci : (to_up ? cd : s);
    z_out = z;
    v_out = (adiff_t)(z - (adiff_s_t)uU);
    u_out = (adiff_t)(z - (adiff_s_t)vL);
    const adiff_w_t di = (adiff_w_t)z - (adiff_w_t)ci;
    const adiff_w_t dd = (adiff_w_t)z - (adiff_w_t)cd;
    fI_out = di <= k.q;
    fD_out = dd <= k.q;
    x_out = fI_out ? (adiff_t)((adiff_w_t)k.op - di) : (adiff_t)k.oe;
    y_out = fD_out ? (adiff_t)((adiff_w_t)k.op - dd) : (adiff_t)k.oe;
    const ap_uint<2> dir = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
    tbp = (tbp_t)dir | (fL ? (tbp_t)4 : (tbp_t)0) | (fU ? (tbp_t)8 : (tbp_t)0);
}

// ------------------------------------------------------------------------------------------------------ fill
// swg_short3cs: C-slow (2-way) free-running fill = notes/swg_short/fill_swg_cs2_gn.cpp (v4 cell split in 2 stages,
// 2 chain registers per PE, per-stream rings, H hold, 2-cycle scanner) inside the kernel's control.
// Two pair streams per engine, interleaved by cycle parity: ph = stream whose column is generated, precomputed and in
// stage 1 this cycle; stage 2 / store / tracker compare run stream 1 - ph. Stream s = pair parity within the call
// (pairs kb even -> stream 0, odd -> stream 1) = walker set s = Gather's kb & 1, so walkers and Gather are unchanged.
// Every per-stream control scalar sits in a 2-deep ring (cs0 = stream ph, cs1 = 1 - ph) rotated every cycle.
// Store: 2 sets (= streams) x SNBK banks x 4 slots x SL columns (each stream's pair lives ~2x longer in flight: 4 slots
// per stream, credit <= 3 outstanding before an injection). Per-stream loader FIFOs (qws / rws / metas [2]).
#define NSLOT 4
#define SDEPTH (NSLOT * SLA)
typedef ap_uint<24> cnt_t;   // pairs per engine per call (n_kb)
struct scmd_t { cnt_t n; sc_t k; }; // per-call command to the free-running fill (LoaderR, one per engine per call)
typedef ap_uint<SL_LOG + 1> col_t;
typedef ap_uint<8 * SG> dly_t;      // per-row deskew line, 4 b per cycle, up to 62 cycles
typedef ap_uint<2> slot_t;

// per-stream control (ring element)
struct FCs
{
    cnt_t n, ninj;           // pairs of this stream in the call, injected
    bool more;               // ninj < n
    col_t col;               // column of the current pair, SL = between pairs
    ln_t lq, lr;
    bool have_meta;
    smeta_t m;
    sw_t rw, qw;
    ap_uint<7> qleft;
    ap_uint<10> qcnt;
    bool qfull;
    ap_uint<3> ic;           // injected pairs mod 8 (credit vs dc)
    ln_t lqa;                // eop latch: Lq and slot of the pair whose eop column entered
    slot_t eslot;
    bool son;                // scanner of this stream: on, index, Lq, slot, best
    ap_uint<PE_LOG + 1> si;
    ln_t slq;
    slot_t sslot;
    h_t sbs;
    rowi_t sbi;
    colj_t sbj;
#ifndef __SYNTHESIS__
    long ep_pair, s_pair; int elr, slr; // csim: stream-local pair index / Lr latched at eop / scanner start
#endif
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
    // input regs and the column metadata chain: input -> m1[0] -> m2[0] -> m1[1] -> ... -> m2[PE-1] -> m1[PE]
    bool rpi, tki, epi;
    colj_t ji;
    char_t ri;
    bool rp1[SPE + 1], tk1[SPE + 1], ep1[SPE + 1];
    colj_t j1[SPE + 1];
    char_t r1[SPE + 1];
    bool rp2[SPE], tk2[SPE], ep2[SPE];
    colj_t j2[SPE];
    char_t r2[SPE];
    char_t qa[SPE], qb[SPE], qn0[SPE], qn1[SPE], qc0[SPE], qc1[SPE]; // staging chain (ph / 1-ph), q_next / q_cur rings
    h_t Hp[SPE];
    adiff_s_t sS[SPE], sT[SPE], sp1[SPE];
    h_t Hm[SPE];
    adiff_s_t zm[SPE], cim[SPE], cdm[SPE];
    adiff_t vLm[SPE], xLm[SPE], uUm[SPE];
    bool fLm[SPE], fUm[SPE];
    ap_uint<2> dirm[SPE];
    adiff_t v[SPE], x[SPE], ub[SPE], yb[SPE];
    bool fI[SPE], fb[SPE];
    h_t H[SPE];
    h_t bst0[SPE], bst1[SPE], shb0[SPE], shb1[SPE];
    colj_t bj0[SPE], bj1[SPE], shj0[SPE], shj1[SPE];
    dly_t dly[SPE];
    ap_uint<SL_LOG> gc0[SNBK], gc1[SNBK];
    slot_t gp0[SNBK], gp1[SNBK];
    // scanner read register (stream ph reads at cycle t, stream 1 - ph compares at t + 1)
    bool scv, scl;
    slot_t scs;              // the stream's slot travels with the read (the next pair's scan may start before the last compare)
#ifndef __SYNTHESIS__
    long scp; int scr;
#endif
    h_t sch;
    colj_t scj;
    ap_uint<PE_LOG + 1> scx;
};

#ifndef __SYNTHESIS__
template <int B>
static void FillPoison(FillSt &st);
#endif

template <int B>
static bool FillIter(FillSt &st, hls::stream<scmd_t> &cmd, hls::stream<sw_t> (&qws)[2], hls::stream<sw_t> (&rws)[2],
                     hls::stream<smeta_t> (&metas)[2], hls::stream<sreq_t> (&req)[2], hls::stream<spkt_t> (&words)[2],
                     hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
#pragma HLS inline
    static bw_t mem[2][SNBK][SDEPTH];
#pragma HLS array_partition variable = mem type = complete dim = 1
#pragma HLS array_partition variable = mem type = complete dim = 2
#pragma HLS bind_storage variable = mem type = ram_s2p impl = bram
#pragma HLS dependence variable = mem type = inter false
#pragma HLS dependence variable = mem type = intra false
#ifndef __SYNTHESIS__
    static int wc[2][NSLOT]; // csim store-completeness: valid words stored per (stream, slot) since the pair's token
#endif
    const sc_t &k = st.k;
    const ap_uint<1> ph = st.ph;
#ifndef __SYNTHESIS__
    static long cyc = 0; cyc++;
    static const bool dbg = getenv("CSDBG") != 0;
#endif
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
            for (int s = 0; s < 2; s++) for (int t = 0; t < NSLOT; t++) wc[s][t] = 0;
#endif
            // idle: both streams drained (every pair done), only invalid columns in the array
            const cnt_t n0 = (c.n + 1) >> 1, n1 = c.n >> 1; // stream 0 = even pairs
            st.n = c.n; st.k = c.k; st.ndone = 0; alive_n = c.n > 0;
            a.n = ph ? n1 : n0; b.n = ph ? n0 : n1;
            a.ninj = 0; b.ninj = 0; a.more = a.n > 0; b.more = b.n > 0; a.ic = 0; b.ic = 0;
            st.dc[0] = 0; st.dc[1] = 0;
            for (int s = 0; s < 2; s++) st.rs[s].c = -1;
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                st.gp0[g] = 3; st.gp1[g] = 3; // first token -> slot 0
            }
#ifndef __SYNTHESIS__
            a.ep_pair = -1; b.ep_pair = -1; a.s_pair = -1; b.s_pair = -1;
#endif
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
    colj_t in_j = 0;
    if (!a.have_meta && a.more)
    {
        smeta_t m;
        const bool gm = ph ? metas[1].read_nb(m) : metas[0].read_nb(m);
        if (gm) { a.m = m; a.have_meta = true; }
    }
    const ap_uint<3> outst = (ap_uint<3>)(a.ic - st.dc[ph]);
#if MUT == 4
    const bool credit = outst <= NSLOT; // MUT4: credit one pair short (slot overrun)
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
                a.rw = w; a.lq = a.m.lq; a.lr = a.m.lr; a.have_meta = false;
                in_tok = true; in_vld = true; in_r = (char_t)w.range(1, 0); in_j = 0;
#ifndef __SYNTHESIS__
                if (dbg && B == 0) fprintf(stderr, "TOK cyc=%ld ph=%d\n", cyc, (int)ph);
#endif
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
            in_j = (colj_t)a.col;
            in_eop = (a.col == SL - 1);
            a.col = in_eop ? (col_t)SLA : (col_t)(a.col + 1); // SLA (bit SL_LOG) = between pairs
            if (in_eop)
            {
#ifndef __SYNTHESIS__
                if (dbg && B == 0) fprintf(stderr, "EOP cyc=%ld ph=%d ninj=%d\n", cyc, (int)ph, (int)a.ninj);
#endif
                a.lqa = a.lq;
#if MUT == 9
                a.eslot = (slot_t)a.ninj; // MUT9: wrong store slot handed to the walker
#else
                a.eslot = (slot_t)(a.ninj - 1);
#endif
#ifndef __SYNTHESIS__
                a.ep_pair = (long)a.ninj - 1; a.elr = a.lr;
#endif
            }
        }
    }

    // ---- scanner: compare (stream 1 - ph, value read last cycle) -> job; read (stream ph)
    if (st.scv)
    {
#if MUT == 3
        if (st.scl && (st.scx == 0 || st.sch >= b.sbs)) // MUT3: non-strict scanner
#else
        if (st.scl && (st.scx == 0 || st.sch > b.sbs))
#endif
        {
            b.sbs = st.sch; b.sbi = (rowi_t)st.scx; b.sbj = st.scj;
        }
        if (st.scx == SPE - 1)
        {
#ifndef __SYNTHESIS__
            if (dbg && B == 0) fprintf(stderr, "JOB cyc=%ld s2=%d slot=%d\n", cyc, (int)s2, (int)b.sslot);
#endif
            sjob_t j;
            j.bi = b.sbi; j.bj = b.sbj; j.slot = st.scs; j.dr = false;
#ifndef __SYNTHESIS__
            if (st.scp >= 0 && wc[s2][st.scs] != SNBK * st.scr)
                fprintf(stderr, "SWG_STORE_LATE engine %d stream %d pair %ld stored %d of %d words at job issue\n", B,
                        (int)s2, st.scp, wc[s2][st.scs], SNBK * st.scr);
            if (st.jpend[s2]) fprintf(stderr, "SWG_JOB_OVERRUN engine %d stream %d\n", B, (int)s2);
#endif
            st.jpk[s2] = j;
            st.jpend[s2] = true;
        }
    }
    st.scv = a.son;
    if (a.son)
    {
        st.sch = st.shb0[a.si]; st.scj = st.shj0[a.si]; st.scx = a.si; st.scl = a.si < a.slq; // row < Lq at the read
        st.scs = a.sslot;
#ifndef __SYNTHESIS__
        st.scp = a.s_pair; st.scr = a.slr;
#endif
        if (a.si == SPE - 1) a.son = false;
        a.si = a.si + 1;
    }

    // ---- tracker (stream ph): PE m's cell of the last stage 2 = H[m], its column now in m1[m + 1]
    for (int m = 0; m < SPE; m++)
    {
#pragma HLS unroll
#if MUT == 2
        const bool take = st.rp1[m + 1] && (st.tk1[m + 1] || st.H[m] >= st.bst0[m]); // MUT2: non-strict tracker
#else
        const bool take = st.rp1[m + 1] && (st.tk1[m + 1] || st.H[m] > st.bst0[m]);
#endif
        const h_t nb = take ? st.H[m] : st.bst0[m];
        const colj_t nj = take ? st.j1[m + 1] : st.bj0[m];
#if MUT == 14
        st.bst0[m] = nb; st.bj0[m] = nj; // MUT14 (stream swap): one tracker shared by both streams
#else
        st.bst0[m] = st.bst1[m]; st.bj0[m] = st.bj1[m];
        st.bst1[m] = nb; st.bj1[m] = nj;
#endif
        const h_t ob = st.shb0[m];
        const colj_t oj = st.shj0[m];
        st.shb0[m] = st.shb1[m]; st.shj0[m] = st.shj1[m];
        st.shb1[m] = st.ep1[m + 1] ? nb : ob; st.shj1[m] = st.ep1[m + 1] ? nj : oj; // ring: stream ph's shadow
    }
    if (st.ep1[1])
    {
#ifndef __SYNTHESIS__
        if (dbg && B == 0) fprintf(stderr, "SCAN cyc=%ld ph=%d\n", cyc, (int)ph);
#endif
        a.son = true; a.si = 0; a.slq = a.lqa; a.sslot = a.eslot;
#ifndef __SYNTHESIS__
        a.s_pair = a.ep_pair; a.slr = a.elr;
#endif
    }

    // ---- stage 2 (stream 1 - ph) from mid regs; stage 1 (stream ph) from out regs; precompute (stream ph)
    adiff_t v_n[SPE], x_n[SPE], ub_n[SPE], yb_n[SPE];
    bool fI_n[SPE], fb_n[SPE];
    h_t H_n[SPE];
    tbp_t tb[SPE];
    adiff_s_t zm_n[SPE], cim_n[SPE], cdm_n[SPE];
    adiff_t vLm_n[SPE], xLm_n[SPE], uUm_n[SPE];
    bool fLm_n[SPE], fUm_n[SPE];
    ap_uint<2> dirm_n[SPE];
    adiff_s_t sS_n[SPE], sT_n[SPE];
    h_t Hm_n[SPE];
    char_t qc0_n[SPE], qc1_n[SPE], qn0_n[SPE], qn1_n[SPE];
#pragma HLS array_partition variable = v_n type = complete
#pragma HLS array_partition variable = x_n type = complete
#pragma HLS array_partition variable = ub_n type = complete
#pragma HLS array_partition variable = yb_n type = complete
#pragma HLS array_partition variable = fI_n type = complete
#pragma HLS array_partition variable = fb_n type = complete
#pragma HLS array_partition variable = H_n type = complete
#pragma HLS array_partition variable = tb type = complete
#pragma HLS array_partition variable = zm_n type = complete
#pragma HLS array_partition variable = cim_n type = complete
#pragma HLS array_partition variable = cdm_n type = complete
#pragma HLS array_partition variable = vLm_n type = complete
#pragma HLS array_partition variable = xLm_n type = complete
#pragma HLS array_partition variable = uUm_n type = complete
#pragma HLS array_partition variable = fLm_n type = complete
#pragma HLS array_partition variable = fUm_n type = complete
#pragma HLS array_partition variable = dirm_n type = complete
#pragma HLS array_partition variable = sS_n type = complete
#pragma HLS array_partition variable = sT_n type = complete
#pragma HLS array_partition variable = Hm_n type = complete
#pragma HLS array_partition variable = qc0_n type = complete
#pragma HLS array_partition variable = qc1_n type = complete
#pragma HLS array_partition variable = qn0_n type = complete
#pragma HLS array_partition variable = qn1_n type = complete
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        // stage 2 (ADiffPES plain form, second half)
        {
            const adiff_s_t z = st.zm[i];
            const adiff_t vo = (adiff_t)(z - (adiff_s_t)st.uUm[i]);
            const adiff_t uo = (adiff_t)(z - (adiff_s_t)st.vLm[i]);
            const adiff_w_t di = (adiff_w_t)z - (adiff_w_t)st.cim[i];
            const adiff_w_t dd = (adiff_w_t)z - (adiff_w_t)st.cdm[i];
            const bool fio = di <= k.q;
            const bool fdo = dd <= k.q;
            const adiff_t xo = fio ? (adiff_t)((adiff_w_t)k.op - di) : (adiff_t)k.oe;
            const adiff_t yo = fdo ? (adiff_t)((adiff_w_t)k.op - dd) : (adiff_t)k.oe;
            tb[i] = (tbp_t)st.dirm[i] | (st.fLm[i] ? (tbp_t)4 : (tbp_t)0) | (st.fUm[i] ? (tbp_t)8 : (tbp_t)0);
#if MUT == 8
            H_n[i] = st.Hm[i] + (h_t)z; // MUT8: no H hold over invalid columns / bubbles
#else
            H_n[i] = st.rp2[i] ? (h_t)(st.Hm[i] + (h_t)z) : st.Hp[i];
#endif
            v_n[i] = st.rp2[i] ? vo : st.vLm[i]; // own state: hold on an invalid column (data mux, shared registers)
            x_n[i] = st.rp2[i] ? xo : st.xLm[i];
            fI_n[i] = st.rp2[i] ? fio : st.fLm[i];
            if (i + 1 < SPE) { ub_n[i + 1] = uo; yb_n[i + 1] = yo; fb_n[i + 1] = fdo; }
        }
        // stage 1 (first half)
        {
#if MUT == 11
            const adiff_t vL = st.v[i]; // MUT11: no left-state reset at the token
            const adiff_t xL = st.x[i];
            const bool fL = st.fI[i];
#else
            const adiff_t vL = st.tk1[i] ? (adiff_t)0 : st.v[i];
            const adiff_t xL = st.tk1[i] ? (adiff_t)k.oe : st.x[i];
            const bool fL = st.tk1[i] ? false : st.fI[i];
#endif
            const adiff_t uU = (i == 0) ? (adiff_t)0 : st.ub[i];
            const adiff_t yU = (i == 0) ? (adiff_t)k.oe : st.yb[i];
            const bool fU = (i == 0) ? false : st.fb[i];
            const adiff_s_t s = st.sp1[i];
            const adiff_s_t cI = (adiff_s_t)vL + (adiff_s_t)xL;
            const adiff_s_t cD = (adiff_s_t)uU + (adiff_s_t)yU;
            const bool to_left = (cI >= cD) && (cI >= s);
            const bool to_up = !to_left && (cD >= s);
            zm_n[i] = to_left ? cI : (to_up ? cD : s);
            Hm_n[i] = (st.tk1[i] ? (h_t)0 : st.H[i]) - (h_t)vL;
            cim_n[i] = cI; cdm_n[i] = cD; vLm_n[i] = vL; xLm_n[i] = xL; uUm_n[i] = uU; fLm_n[i] = fL; fUm_n[i] = fU;
            dirm_n[i] = to_left ? (ap_uint<2>)1 : (to_up ? (ap_uint<2>)3 : (ap_uint<2>)2);
        }
        // precompute s' / D0 for the stream-ph column entering PE i's stage 1 two cycles from now
        {
            const bool tkn = (i == 0) ? in_tok : st.tk1[i - 1];
            const char_t rn = (i == 0) ? in_r : st.r1[i - 1];
            const char_t qn = tkn ? ((i == 0) ? st.qa[0] : st.qn0[i]) : st.qc0[i];
#if MUT == 1
            const h_t D0n = (i == 0) ? (h_t)0 : st.H[i - 1]; // MUT1: no D0 reset at the pair boundary
#else
            const h_t D0n = (tkn || i == 0) ? (h_t)0 : st.H[i - 1];
#endif
            const adiff_s_t s = (qn == rn) ? k.sm : k.sx;
            const adiff_s_t t = (D0n > (h_t)k.nslo) ? k.slo : (adiff_s_t)(-D0n);
            sS_n[i] = s; sT_n[i] = t;
            qc0_n[i] = st.qc1[i]; qc1_n[i] = qn;                          // ring: q_cur of stream ph
            qn0_n[i] = st.qn1[i]; qn1_n[i] = in_tok ? st.qa[i] : st.qn0[i]; // ring: q_next of stream ph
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
        if (st.rp2[top])
        {
            const ap_uint<SL_LOG + 2> ad = ((ap_uint<SL_LOG + 2>)pc << SL_LOG) | (ap_uint<SL_LOG + 2>)c;
#if MUT == 15
            if (ph == 0) mem[0][g][ad] = w; // MUT15 (stream swap): store into the stage-1 stream's set
            else mem[1][g][ad] = w;
#else
            if (s2 == 0) mem[0][g][ad] = w;
            else mem[1][g][ad] = w;
#endif
#ifndef __SYNTHESIS__
            if (st.tk2[top] && g == 0) wc[s2][pc] = 0;
            wc[s2][pc]++;
#endif
        }
        const ap_uint<SL_LOG> cn = st.rp2[top] ? (ap_uint<SL_LOG>)(c + 1) : st.gc1[g];
        const slot_t pn = st.rp2[top] ? pc : st.gp1[g];
        st.gc1[g] = st.gc0[g]; st.gp1[g] = st.gp0[g]; // ring: next cycle's stage-2 stream is this cycle's ph
        st.gc0[g] = cn; st.gp0[g] = pn;
    }

    // ---- commit cell registers
    for (int i = 0; i < SPE; i++)
    {
#pragma HLS unroll
        st.v[i] = v_n[i]; st.x[i] = x_n[i]; st.fI[i] = fI_n[i]; st.Hp[i] = st.H[i]; st.H[i] = H_n[i];
        if (i > 0) { st.ub[i] = ub_n[i]; st.yb[i] = yb_n[i]; st.fb[i] = fb_n[i]; }
        st.zm[i] = zm_n[i]; st.cim[i] = cim_n[i]; st.cdm[i] = cdm_n[i]; st.vLm[i] = vLm_n[i]; st.xLm[i] = xLm_n[i];
        st.uUm[i] = uUm_n[i]; st.fLm[i] = fLm_n[i]; st.fUm[i] = fUm_n[i]; st.dirm[i] = dirm_n[i];
        st.Hm[i] = Hm_n[i];
        st.sp1[i] = (st.sS[i] > st.sT[i]) ? st.sS[i] : st.sT[i]; st.sS[i] = sS_n[i]; st.sT[i] = sT_n[i];
        st.qc0[i] = qc0_n[i]; st.qc1[i] = qc1_n[i]; st.qn0[i] = qn0_n[i]; st.qn1[i] = qn1_n[i];
    }
    // column chain: m2[PE-1] -> m1[PE] ... m1[0] -> m2[0], input reg -> m1[0]
    {
        bool rp2o[SPE], tk2o[SPE], ep2o[SPE];
        colj_t j2o[SPE];
        char_t r2o[SPE];
#pragma HLS array_partition variable = rp2o type = complete
#pragma HLS array_partition variable = tk2o type = complete
#pragma HLS array_partition variable = ep2o type = complete
#pragma HLS array_partition variable = j2o type = complete
#pragma HLS array_partition variable = r2o type = complete
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            rp2o[i] = st.rp2[i]; tk2o[i] = st.tk2[i]; ep2o[i] = st.ep2[i]; j2o[i] = st.j2[i]; r2o[i] = st.r2[i];
        }
        for (int i = 0; i < SPE; i++)
        {
#pragma HLS unroll
            st.rp2[i] = st.rp1[i]; st.tk2[i] = st.tk1[i]; st.ep2[i] = st.ep1[i]; st.j2[i] = st.j1[i]; st.r2[i] = st.r1[i];
        }
        for (int i = SPE; i > 0; i--)
        {
#pragma HLS unroll
            st.rp1[i] = rp2o[i - 1]; st.tk1[i] = tk2o[i - 1]; st.ep1[i] = ep2o[i - 1]; st.j1[i] = j2o[i - 1];
            st.r1[i] = r2o[i - 1];
        }
        st.rp1[0] = st.rpi; st.tk1[0] = st.tki; st.ep1[0] = st.epi; st.j1[0] = st.ji; st.r1[0] = st.ri;
        st.rpi = in_vld; st.tki = in_tok; st.epi = in_eop; st.ji = in_j; st.ri = in_r;
    }

    // ---- query staging of stream ph (one base per cycle of this stream from its injection on), ring rotation
    bool qsh = false;
    char_t qbase = 0;
    if (in_tok) { a.qcnt = 0; a.qfull = false; }
    if (!a.qfull)
    {
        if (a.qleft == 0)
        {
            sw_t w;
            const bool gq = ph ? qws[1].read_nb(w) : qws[0].read_nb(w);
            if (gq) { a.qw = w; a.qleft = 64; }
        }
        if (a.qleft > 0)
        {
            qsh = true;
            qbase = (char_t)a.qw.range(1, 0);
            a.qw >>= 2;
            a.qleft--;
            a.qfull = (a.qcnt == SPE - 1);
#if (SPE % 64) != 0 && MUT != 17 // MUT17: the padding is not dropped (shifts into the next query)
            if (a.qcnt == SPE - 1) a.qleft = 0; // short150: drop the rest of the pair's last query word (padding)
#endif
            a.qcnt++;
        }
    }
    {
        char_t qo[SPE];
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
#if MUT == 16
            st.qb[i] = (i == SPE - 1) ? (qsh ? qbase : qo[i]) : qo[i + 1]; // MUT16: staging shifts on a bubble
#else
            st.qb[i] = qsh ? ((i == SPE - 1) ? qbase : qo[i + 1]) : qo[i];
#endif
        }
    }

    // ---- walker column reads (one per set per cycle)
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        if (st.rs[s].c >= 0)
        {
            const ap_uint<SL_LOG + 2> ad = ((ap_uint<SL_LOG + 2>)st.rs[s].slot << SL_LOG) | (ap_uint<SL_LOG + 2>)(st.rs[s].c & (SLA - 1));
            bw_t bb[SNBK];
#pragma HLS array_partition variable = bb type = complete
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                bb[g] = mem[s][g][ad];
            }
            const ap_uint<4> g = st.rs[s].g;
            spkt_t p;
            p.w = ((win_t)bb[g] << (4 * SG)) | (win_t)(g == 0 ? (bw_t)0 : bb[g - 1]);
            p.ep = st.rs[s].ep;
#ifndef __SYNTHESIS__
            if (words[s].size() >= 8) continue; // csim: emulate the hardware FIFO depth (8)
#endif
            if (words[s].write_nb(p)) st.rs[s].c--;
        }
    }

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
    for (int i = 0; i <= SPE; i++) { PZc(st.j1[i], l); PZc(st.r1[i], l); }
    for (int i = 0; i < SPE; i++)
    {
        PZc(st.j2[i], l); PZc(st.r2[i], l); PZc(st.qn0[i], l); PZc(st.qn1[i], l); PZc(st.qc0[i], l); PZc(st.qc1[i], l);
        PZc(st.Hp[i], l); PZc(st.sS[i], l); PZc(st.sT[i], l); PZc(st.sp1[i], l); PZc(st.Hm[i], l);
        PZc(st.zm[i], l); PZc(st.cim[i], l); PZc(st.cdm[i], l); PZc(st.vLm[i], l); PZc(st.xLm[i], l); PZc(st.uUm[i], l);
        PZc(st.fLm[i], l); PZc(st.fUm[i], l); PZc(st.dirm[i], l);
        PZc(st.v[i], l); PZc(st.x[i], l); PZc(st.ub[i], l); PZc(st.yb[i], l); PZc(st.fI[i], l); PZc(st.fb[i], l);
        PZc(st.H[i], l); PZc(st.bst0[i], l); PZc(st.bst1[i], l); PZc(st.bj0[i], l); PZc(st.bj1[i], l);
        PZc(st.shb0[i], l); PZc(st.shb1[i], l); PZc(st.shj0[i], l); PZc(st.shj1[i], l);
        unsigned r[8];
        for (int t = 0; t < 8; t++) PZc(r[t], l);
        st.dly[i] = 0;
        for (int t = 0; t < 8; t++) st.dly[i] = (st.dly[i] << 32) | r[t];
    }
    for (int g = 0; g < SNBK; g++) { PZc(st.gc0[g], l); PZc(st.gc1[g], l); }
    PZc(st.k.sm, l); PZc(st.k.sx, l); PZc(st.k.op, l); PZc(st.k.oe, l); PZc(st.k.slo, l); PZc(st.k.nslo, l); PZc(st.k.q, l);
}
#endif

// Power-on state (once; a call arms through the call command). Only control is reset.
static inline void FCsPowerOn(FCs &c)
{
#pragma HLS inline
    c.n = 0; c.ninj = 0; c.more = false; c.col = SLA; c.lq = 0; c.lr = 0; c.have_meta = false; c.m.lq = 0; c.m.lr = 0;
    c.rw = 0; c.qw = 0; c.qleft = 0; c.qcnt = 0; c.qfull = false; c.ic = 0; c.lqa = 0; c.eslot = 0;
    c.son = false; c.si = 0; c.slq = 0; c.sslot = 0; c.sbs = 0; c.sbi = 0; c.sbj = 0;
#ifndef __SYNTHESIS__
    c.ep_pair = -1; c.s_pair = -1; c.elr = 0; c.slr = 0;
#endif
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
    st.rpi = false; st.tki = false; st.epi = false; st.ji = 0; st.ri = 0;
    st.scv = false; st.scl = false; st.scs = 0; st.sch = 0;
#ifndef __SYNTHESIS__
    st.scp = -1; st.scr = 0;
#endif st.scj = 0; st.scx = 0;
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
        st.gp0[g] = 3; st.gp1[g] = 3;
    }
#ifndef __SYNTHESIS__
    for (int i = 0; i < SPE; i++) { st.qa[i] = (i * 7 + B) & 3; st.qb[i] = (i * 5 + B) & 3; }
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
static void LoaderQ(const ap_uint<FAST_BEAT_BITS> *querys, int n_kb, hls::stream<sw_t> (&qws)[N_BLOCKS][2])
{
#pragma HLS inline off
    const int QB = MAX_QUERY_LENGTH / 64;
LdQ:
    for (int kb = 0; kb < n_kb; kb++)
    {
#pragma HLS loop_tripcount min = 64 max = 64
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
                    hls::stream<smeta_t> (&metas)[N_BLOCKS][2])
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
static void FillTask(hls::stream<scmd_t> &cmd, hls::stream<sw_t> (&qws)[2], hls::stream<sw_t> (&rws)[2],
                     hls::stream<smeta_t> (&metas)[2], hls::stream<sreq_t> (&req)[2], hls::stream<spkt_t> (&words)[2],
                     hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
    FillSt st;
#pragma HLS array_partition variable = st.dc type = complete
#pragma HLS array_partition variable = st.jpend type = complete
#pragma HLS array_partition variable = st.jpk type = complete
#pragma HLS array_partition variable = st.rs type = complete
#pragma HLS array_partition variable = st.rp1 type = complete
#pragma HLS array_partition variable = st.tk1 type = complete
#pragma HLS array_partition variable = st.ep1 type = complete
#pragma HLS array_partition variable = st.j1 type = complete
#pragma HLS array_partition variable = st.r1 type = complete
#pragma HLS array_partition variable = st.rp2 type = complete
#pragma HLS array_partition variable = st.tk2 type = complete
#pragma HLS array_partition variable = st.ep2 type = complete
#pragma HLS array_partition variable = st.j2 type = complete
#pragma HLS array_partition variable = st.r2 type = complete
#pragma HLS array_partition variable = st.qa type = complete
#pragma HLS array_partition variable = st.qb type = complete
#pragma HLS array_partition variable = st.qn0 type = complete
#pragma HLS array_partition variable = st.qn1 type = complete
#pragma HLS array_partition variable = st.qc0 type = complete
#pragma HLS array_partition variable = st.qc1 type = complete
#pragma HLS array_partition variable = st.Hp type = complete
#pragma HLS array_partition variable = st.sS type = complete
#pragma HLS array_partition variable = st.sT type = complete
#pragma HLS array_partition variable = st.sp1 type = complete
#pragma HLS array_partition variable = st.Hm type = complete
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
#pragma HLS array_partition variable = st.H type = complete
#pragma HLS array_partition variable = st.bst0 type = complete
#pragma HLS array_partition variable = st.bst1 type = complete
#pragma HLS array_partition variable = st.shb0 type = complete
#pragma HLS array_partition variable = st.shb1 type = complete
#pragma HLS array_partition variable = st.bj0 type = complete
#pragma HLS array_partition variable = st.bj1 type = complete
#pragma HLS array_partition variable = st.shj0 type = complete
#pragma HLS array_partition variable = st.shj1 type = complete
#pragma HLS array_partition variable = st.dly type = complete
#pragma HLS array_partition variable = st.gc0 type = complete
#pragma HLS array_partition variable = st.gc1 type = complete
#pragma HLS array_partition variable = st.gp0 type = complete
#pragma HLS array_partition variable = st.gp1 type = complete
    FillPowerOn<B>(st);
FillLoop:
    for (;;)
    {
#pragma HLS pipeline II = 1
        FillIter<B>(st, cmd, qws, rws, metas, req, words, jobs, done);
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
    static void run(int n_kb, hls::stream<scmd_t> (&cmds)[N_BLOCKS], hls::stream<sw_t> (&qws)[N_BLOCKS][2], hls::stream<sw_t> (&rws)[N_BLOCKS][2],
                    hls::stream<smeta_t> (&metas)[N_BLOCKS][2], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                    hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2])
    {
#pragma HLS inline
        Engines<B - 1>::run(n_kb, cmds, qws, rws, metas, req, words, jobs, done, outs);
        hls_thread_local hls::task fill_t(FillTask<B>, cmds[B], qws[B], rws[B], metas[B], req[B], words[B], jobs[B], done[B]);
        hls_thread_local hls::task walk0_t(WalkTask<B, 0>, jobs[B][0], req[B][0], words[B][0], outs[B][0], done[B][0]);
        hls_thread_local hls::task walk1_t(WalkTask<B, 1>, jobs[B][1], req[B][1], words[B][1], outs[B][1], done[B][1]);
    }
};
template <>
struct Engines<-1>
{
    static void run(int, hls::stream<scmd_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS][2], hls::stream<sw_t> (&)[N_BLOCKS][2],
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
                     hls::stream<sw_t> (&qws)[N_BLOCKS][2], hls::stream<sw_t> (&rws)[N_BLOCKS][2],
                     hls::stream<smeta_t> (&metas)[N_BLOCKS][2], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                     hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                     hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2], unsigned &lcg)
    {
        bool any = CsimEng<B - 1>::step(fs, ws, cmds, qws, rws, metas, req, words, jobs, done, outs, lcg);
        lcg = lcg * 1103515245u + 12345u;
        const int jit = getenv("SHORT_JITTER") ? (lcg >> 16) % 3 : 1; // 0..2 iterations of each process per round
        for (int i = 0; i < jit; i++)
        {
            any |= FillIter<B>(fs[B], cmds[B], qws[B], rws[B], metas[B], req[B], words[B], jobs[B], done[B]);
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
                     hls::stream<sw_t> (&)[N_BLOCKS][2], hls::stream<smeta_t> (&)[N_BLOCKS][2],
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
    LoaderQ(querys, n_kb, qws);
    LoaderR(references, ql, rl, n_kb, k, cmds, rws, metas);
#ifdef __SYNTHESIS__
    Engines<N_BLOCKS - 1>::run(n_kb, cmds, qws, rws, metas, req, words, jobs, done, outs);
#else
    {
        static FillSt fs[N_BLOCKS];
        static WalkSt ws[N_BLOCKS][2];
        static unsigned lcg = 12345;
        CsimEng<N_BLOCKS - 1>::init(fs, ws, n_kb);
        long rounds = 0;
        while (CsimEng<N_BLOCKS - 1>::step(fs, ws, cmds, qws, rws, metas, req, words, jobs, done, outs, lcg))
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
        bool bad = !beats.empty() || !ijs.empty();
        for (int b = 0; b < N_BLOCKS; b++)
        {
            bad |= !cmds[b].empty();
            for (int s = 0; s < 2; s++) bad |= !qws[b][s].empty() || !rws[b][s].empty() || !metas[b][s].empty();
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
        k.sm = (adiff_s_t)(M < slo ? slo : M);
        k.sx = (adiff_s_t)(X < slo ? slo : X);
        k.op = (adiff_s_t)E;
        k.oe = (adiff_s_t)oe;
        k.slo = (adiff_s_t)slo;
        k.nslo = (adiff_s_t)(-slo);
        k.q = (adiff_w_t)(-O);
        ShortCore(querys, references, query_lengths, reference_lengths, k, tb_is, tb_js, tb_streams, n_kb);
    }
}
