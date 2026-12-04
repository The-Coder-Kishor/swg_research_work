// dphls_short4 (notes/short4/NOTES.md): NW-short (global linear, L = 256) with the swg_short3 clock recipe.
// Base: dphls_short (round 1, notes/short/NOTES.md; cell, store, walker semantics and output format unchanged).
// Changes (all from dphls_swg_short3, notes/swg_short3/NOTES.md):
//  - Fill = free-running hls::task (power-on control reset, endless II-1 loop, all stream I/O non-blocking, no stall /
//    enable net, no loop exit). A call arms it through a per-call command {n, scoring} (LoaderR, one per engine),
//    read only while idle. Narrow registered control (short2 form: 24-bit pair counters, alive / more / qfull flags,
//    3-bit per-set injected / done counters).
//  - All per-PE registers are members of the local FillSt (no FillIter statics -> no loop live-out copies under an
//    exit ap_vld; dphls_swg_short "fill-state hoist fix").
//  - Walker job issue: an end-of-slot (eop) flag travels down the array with the column; when it leaves the last PE
//    (plus JX cycles) the job of that pair is formed from a per-set latch (replaces round 1's 4-entry countdown queue).
//    The job goes into a pending register written with write_nb and retried every cycle (lossless); a failed write
//    sets a sticky drop flag (power-on reset only) that travels with every later job -> walker last record -> Gather
//    -> tb_i bit 15 (the host sees a negative tb_i -> mismatch). The slot credit keeps the jobs FIFO from being full,
//    so the flag is a never-expected-event detector.
//  - Walker v2 (free-running hls::task, call-agnostic, epoch never resets): window columns kept ALIGNED (current row's
//    pointer always the top 2 bits of A0, no 64:1 read mux), packets land in registers (no FIFO-data -> decode path),
//    3 buffered columns, out / done written only when not full (the step waits).
//  - Writer -> Gather (no AXI) + AxiW (only gmem2 user; one burst train per chunk of LKC batches) as dphls_short2 /
//    dphls_swg_short3; tb_i / tb_j (= Lq - 1 / Lr - 1) and the drop flag come with the walker's last record.
// m_axi bundles unchanged: gmem0 (queries), gmem1 (lengths, penalties), gmem2 (outputs), gmem3 (references).
// Scoring: run-time, penalties[0] of the call (one scoring per call).
// csim: the processes have feedback (fill <-> walkers), so under !__SYNTHESIS__ the top steps every engine process one
// iteration at a time (round robin, optional jitter, SHORT_SLOWWALK, SHORT_BUBBLE = random mid-pair column bubbles);
// the loaders run before and Gather / AxiW after. FIFOs persist across calls; the fill / walkers are powered on once.
// dphls_short4_io (notes/pcie_io/NOTES.md): dphls_short4_clk + packed PCIe formats behind SHORT_PK_IN / SHORT_PK_OUT
// (include/seq_align_multiple.h; both default on, =0 gives dphls_short4_clk). LoaderQ / LoaderR read 2-bit bases (one
// beat feeds 4 consecutive 64-base words: held and shifted down 128 bits per word); Gather emits the 2-bit path words
// it already holds (word-masked past the path) instead of one byte per code. Cells, walkers, store unchanged.
#include <hls_stream.h>
#ifdef __SYNTHESIS__
#include <hls_task.h>
#endif
#include "params.h"
#include "seq_align_multiple.h"
#include "diff.h"
#ifndef __SYNTHESIS__
#include <cstdio>
#include <cstdlib>
#include <vector>
#endif

#if !defined(FAST_IO) || !defined(FAST_KB) || FAST_TBOUT != 3
#error "dphls_short4 needs FAST_IO, FAST_KB and FAST_TBOUT=3"
#endif
#ifndef MUT
#define MUT 0
#endif
// dphls_short4_clk (notes/nws_clk/NOTES.md): clock fixes behind defines (default on; =0 gives dphls_short4 exactly).
// SHORT_FILL_LA: cell lookahead for PEs 1..SPE-1. The cell cone used to start at tk / in_tok (replicated broadcast) /
//   q_ch / q_next / q_cur / lref / smm / smx; now it starts at three per-PE registers only: sm[k] (the score s - 2g of
//   the column this PE works on, chosen one iteration ahead from qa / lref[k-1] / the registered scoring), v[k] (the
//   left state with the pair-boundary reset already applied, by tk[k-1] one iteration ahead) and ub[k]. qa[k] = the query
//   base of the PE (q_cur one iteration ahead). PE 0 keeps the original form (its token is in_tok of the same iteration).
//   Exactness relies on (a) tokens >= SPE iterations apart (one per slot of SL + 1 >= SPE columns), so for k >= 2 a
//   token at PE k-1 never coincides with in_tok, and (b) a token column always being valid (rp = 1). The scoring is
//   read from registers (smm0 / smx0 at the start of the iteration) and an injection needs alive at the start of the
//   iteration (never in the arm iteration), so a new call's scoring is in st.smm before any PE >= 1 precomputes with it.
// SHORT_WALK_LA: walker stop (r == 0 || c == 0) and emit ((len + 1) % 32 == 0) from registered flags (rz, cz, lq31)
//   updated one step ahead, so the step decision (adv / up / left -> the 3 x 128-bit window selects) skips two zero
//   detects and a 5-bit compare.
#ifndef SHORT_FILL_LA
#define SHORT_FILL_LA 1
#endif
#ifndef SHORT_WALK_LA
#define SHORT_WALK_LA 1
#endif
// SHORT_WALK_STG: the walker's packet goes through a one-packet stage register before the window. The 64-position
//   alignment (k.w << 2 (63 - rr)) now ends at the stage; the window insert takes the staged packet (aligned for the
//   registered rr; shifted by 2 more per up move while it waits) through the up mux only. Reads: when the stage is empty
//   or the window has room (nv < 3, so the stage drains this step). The stage is cleared with the window (job / request).
//   Packet latency +1 cycle inside the walker (window restarts, every 32 rows up).
// SHORT_GA_MERGE: one free-running merge task per engine (MergeTask) reads the engine's two walker output FIFOs in pair
//   order (set 0, 1, 0, ... per call; per-call count from LoaderR), right-aligns the last record (d >>= 64 - 2 (len % 32))
//   and writes one FIFO; Gather reads it with no kb & 1 select and no shift (both were in its 8-engine critical loop).
// SHORT_AXIW_WIDE (include/seq_align_multiple.h): tb_is / tb_js as 512-bit beats built from the chunk's registers (no
//   16-bit lane placement in the gmem2 adapter); 2 beats per chunk of 8 batches instead of 64 + 64 16-bit writes.
#ifndef SHORT_WALK_STG
#define SHORT_WALK_STG 1
#endif
// SHORT_WALK_NORST: the walker's data registers (window, stage, r / c / rr, acc, len, lengths, flags) get no power-on
//   value (they are written at job start / request / packet landing before they are read); only phase, nv, ep and the
//   stage valid are reset. Removes the ~570-load init-state -> Set/Reset net per walker. csim poisons them at power-on.
// SHORT_FSM_TIE: every free-running task waits a task-unique number of cycles after reset (ap_wait_n, 4B + 1 .. 4B + 4)
//   before its loop, so no two tasks' FSM / pipeline-enable registers are logically equivalent: the placer cannot rewire
//   one engine's control loads onto another task's FSM register (place_design physical synthesis, "equivalent driver
//   rewiring", Physopt 32-1030; seen as *_ap_CS_fsm_*_alias nets across processes). Power-on only; no per-call cost.
#ifndef SHORT_WALK_NORST
#define SHORT_WALK_NORST 1
#endif
#ifndef SHORT_FSM_TIE
#define SHORT_FSM_TIE 1
#endif
// SHORT_FILL_CR: the fill's slot credit ((ic - dc of the injection set) <= 1) is a register computed at the end of each
//   iteration from the final counter values (exactly the next iteration's registered values), so the injection decision
//   -> rws read -> 128-bit rw enable (fo ~130) starts at a flag instead of a 3-bit subtract + compare + set select.
#ifndef SHORT_FILL_CR
#define SHORT_FILL_CR 1
#endif
#if SHORT_FSM_TIE
#include "etc/ap_utils.h" // ap_wait_n (empty in csim)
#endif
#ifndef SHORT_GA_MERGE
#define SHORT_GA_MERGE 1
#endif
#if SHORT_GA_MERGE
#define MRG_PARAMS , hls::stream<cnt_t> (&mcmds)[N_BLOCKS], hls::stream<sout_t> (&mrg)[N_BLOCKS]
#define MRG_UNNAMED , hls::stream<cnt_t> (&)[N_BLOCKS], hls::stream<sout_t> (&)[N_BLOCKS]
#define MRG_ARGS , mcmds, mrg
#else
#define MRG_PARAMS
#define MRG_UNNAMED
#define MRG_ARGS
#endif
#define SPE PE_NUM
#define SL MAX_REFERENCE_LENGTH
#define SG 32
#define SNBK (SPE / SG)
static_assert(SPE == MAX_QUERY_LENGTH, "dphls_short4: PE_NUM must equal MAX_QUERY_LENGTH (query resident)");
static_assert(SPE % SG == 0 && SNBK <= 16, "dphls_short4: PE_NUM must be a multiple of 32, <= 512");
static_assert(SL == 256 || SL == 128 || SL == 512, "dphls_short4: SL must be a power of two (slot addressing)");
static_assert(SL % 64 == 0 && SPE % 64 == 0, "dphls_short4: 64-base words");
static_assert(SL + 1 >= SPE, "dphls_short4_clk: the fill lookahead needs tokens >= SPE iterations apart");
// SHORT_PK_LUTRAM (default 0): qbuf / rbuf (the batch's input beats) in LUTRAM instead of registers (csynth with 0:
//   8 x 512 FFs per loader and an 8:1 512-bit read mux; with 1: one RAM read port). Same behaviour.
#ifndef SHORT_PK_LUTRAM
#define SHORT_PK_LUTRAM 0
#endif
#if SHORT_PK_OUT
static_assert(N_BLOCKS <= 8 && 8 % N_BLOCKS == 0, "SHORT_PK_OUT: N_BLOCKS must divide 8 (8 path words per beat)");
#define SHORT_PKF (8 / N_BLOCKS)
#endif
#define SL_LOG (SL == 128 ? 7 : SL == 256 ? 8 : 9)
#define SDEPTH (2 * SL)
#define RPB FAST_TB_ROWS_PER_BEAT
#define CPW 32                                              // path codes (2 b) per 64-bit word
#define PW ((MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) / CPW) // path words per pair (a path has <= Lq + Lr - 1 codes)
#define JX 4                                                // extra eop delay after the last PE before the job
#define EPN (SPE + JX)                                      // eop chain length

typedef ap_uint<2 * SG> bw_t;  // one bank word: 32 rows x 2 b
typedef ap_uint<4 * SG> win_t; // banks g (high) and g-1 (low): rows lo .. lo + 63
typedef ap_uint<3> ep_t;
typedef ap_uint<128> sw_t; // 64 bases
typedef ap_uint<10> ln_t;
typedef ap_uint<24> cnt_t; // pairs per engine per call (n_kb)
struct sreq_t { ap_uint<4> g; ap_int<11> c; ap_uint<1> slot; ep_t ep; };
struct spkt_t { win_t w; ep_t ep; };
struct sjob_t { ln_t lq, lr; ap_uint<1> slot; bool dr; }; // dr: the fill's sticky drop flag
struct sout_t { ap_uint<64> d; ln_t len; bool last; ln_t lq, lr; bool dr; };
struct smeta_t { ln_t lq, lr; };
struct scmd_t { cnt_t n; diff_sm_t smm, smx; }; // per-call command to the free-running fill
typedef ap_uint<SL_LOG + 1> col_t;

// ------------------------------------------------------------------------------------------------------ fill
#if SHORT_FILL_LA
// DiffPE (diff.h) with the score already chosen: sm = (q == r) ? sm_match : sm_mismatch. Same compares, same results.
static inline void DiffPESm(const diff_sm_t sm, const diff_t x, const diff_t y, diff_t &v_out, diff_t &u_out, tbp_t &tbp)
{
#pragma HLS inline
    const diff_sm_t xs = (diff_sm_t)x, ys = (diff_sm_t)y;
    const bool c1 = xs < sm;
    const bool c2a = x < y;
    const bool c2b = sm < ys;
    const bool to_up = c1 ? c2b : c2a;
    const diff_t z = to_up ? y : (c1 ? (diff_t)sm : x);
    v_out = (diff_t)(z - y);
    u_out = (diff_t)(z - x);
    tbp = to_up ? DIFF_TB_UP : (c1 ? DIFF_TB_DIAG : DIFF_TB_LEFT);
}
#endif
struct FillSt
{
    cnt_t n, ninj, ndone;
    bool alive, more;        // call active: ndone < n (registered); ninj < n (registered)
    diff_sm_t smm, smx;      // scoring of the current call (loaded from the call command while idle)
    bool jpend;              // a walker job waits for its write: retried every cycle, lossless
    ap_uint<1> jset;
    sjob_t jpk;
    bool drop;               // sticky (power-on reset only): some jobs write_nb failed (never expected; host-visible)
    col_t col;               // column of the current pair, SL = between pairs (bit SL_LOG set)
    ln_t lq, lr;
    bool have_meta;
    smeta_t m;
    sw_t rw, qw;
    ap_uint<7> qleft;
    ap_uint<10> qcnt;        // query chain count (SPE <= 512)
    bool qfull;              // qcnt == SPE (registered)
    ap_uint<3> dc0, dc1, ic0, ic1; // done / injected pairs per set, mod 8 (outstanding = ic - dc <= 2)
    ap_uint<1> sel;          // set of the next injection (= ninj & 1)
    sreq_t rs[2];
    // end-of-slot latch per set (written at the eop column's entry, read when that eop leaves the chain)
    ln_t elq0, elr0, elq1, elr1;
    ap_uint<1> esl0, esl1;
    ap_uint<1> jsel;         // set of the next job (pairs end in order, sets alternate)
    // per-PE / per-bank registers (members, not FillIter statics; see the header). Only rp / tk / ep (power-on) and
    // gpc (power-on and call arm) are reset; the rest is don't-care until a valid column / token reaches it (csim
    // poisons it at power-on and at every call arm).
    char_t q_cur[SPE], q_next[SPE], q_ch[SPE], lref[SPE];
    bool rp[SPE], tk[SPE];
    bool ep[EPN];
    diff_t v[SPE], ub[SPE];
    ap_uint<2 * SG> dly[SPE];
    ap_uint<SL_LOG> gcol[SNBK];
    ap_uint<2> gpc[SNBK];
#if SHORT_FILL_CR
    bool credit;             // slot credit for this iteration (registered)
#endif
#if SHORT_FILL_LA
    char_t qa[SPE];          // PE k >= 1: query base of the column it works on (q_cur one iteration ahead)
    diff_sm_t sm[SPE];       // PE k >= 1: s - 2g of that column (chosen one iteration ahead)
#endif
#ifndef __SYNTHESIS__
    long ep0, ep1;           // csim: pair index (within the call) latched at eop, per set
    long arm_blk;            // csim: injections the alive-at-start guard held back (arm iteration)
#endif
};

#ifndef __SYNTHESIS__
template <int B>
static void FillPoison(FillSt &st);
#endif

template <int B>
static bool FillIter(FillSt &st, hls::stream<scmd_t> &cmd, hls::stream<sw_t> &qws, hls::stream<sw_t> &rws,
                     hls::stream<smeta_t> &metas, hls::stream<sreq_t> (&req)[2], hls::stream<spkt_t> (&words)[2],
                     hls::stream<sjob_t> (&jobs)[2], hls::stream<bool> (&done)[2])
{
#pragma HLS inline
    char_t (&q_cur)[SPE] = st.q_cur;
    char_t (&q_next)[SPE] = st.q_next;
    char_t (&q_ch)[SPE] = st.q_ch;
    char_t (&lref)[SPE] = st.lref;
    bool (&rp)[SPE] = st.rp;
    bool (&tk)[SPE] = st.tk;
    bool (&ep)[EPN] = st.ep;
    diff_t (&v)[SPE] = st.v;
    diff_t (&ub)[SPE] = st.ub;
    ap_uint<2 * SG> (&dly)[SPE] = st.dly;
    ap_uint<SL_LOG> (&gcol)[SNBK] = st.gcol;
    ap_uint<2> (&gpc)[SNBK] = st.gpc;
    static bw_t mem[2][SNBK][SDEPTH];
#pragma HLS array_partition variable = mem type = complete dim = 1
#pragma HLS array_partition variable = mem type = complete dim = 2
#pragma HLS bind_storage variable = mem type = ram_s2p impl = bram
#pragma HLS dependence variable = mem type = inter false
#pragma HLS dependence variable = mem type = intra false
#ifndef __SYNTHESIS__
    // csim store-completeness check: valid pointer words written per pair of this call (index = pair within the call)
    static std::vector<int> wcnt;
    static std::vector<int> wlr;
    static long gtok[SNBK];
#endif

#if SHORT_FILL_LA
    // registered values at the start of the iteration (the arm below must not reach this iteration's cells / injection)
    const bool alive0 = st.alive;
    const diff_sm_t smm0 = st.smm, smx0 = st.smx;
#endif
    // slot credit from the registered counters (before this iteration's done reads: conservative by one cycle)
#if SHORT_FILL_CR
    const bool credit = st.credit; // computed at the end of the previous iteration from the same counter values
#else
    const ap_uint<3> outst = st.sel ? (ap_uint<3>)(st.ic1 - st.dc1) : (ap_uint<3>)(st.ic0 - st.dc0);
#if MUT == 4
    const bool credit = outst <= 2; // MUT4: credit one pair short
#else
    const bool credit = outst <= 1;
#endif
#endif

    // walker credits and read requests
    ap_uint<2> nd = 0;
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        bool d;
        if (done[s].read_nb(d))
        {
            if (s == 0) st.dc0++;
            else st.dc1++;
            nd++;
        }
        sreq_t r;
        if (req[s].read_nb(r)) st.rs[s] = r;
    }
    {
        const cnt_t ndn = st.ndone + nd;
        st.ndone = ndn;
        bool alive_n = ndn < st.n; // idle: ndone == n, no dones arrive
        scmd_t c;
        if (!st.alive && cmd.read_nb(c))
        {
#ifndef __SYNTHESIS__
            FillPoison<B>(st); // registers left from the previous call are don't-care (the scoring is loaded below)
#endif
            // arm a call. Idle means every pair of the previous call is done (its token / eop / store writes have left
            // the array, its job was taken), so the control below can be re-armed safely.
            st.n = c.n; st.smm = c.smm; st.smx = c.smx; st.ninj = 0; st.ndone = 0; st.more = c.n > 0;
            alive_n = c.n > 0;
            st.dc0 = 0; st.dc1 = 0; st.ic0 = 0; st.ic1 = 0; st.sel = 0; st.jsel = 0;
            for (int s = 0; s < 2; s++) st.rs[s].c = -1;
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                gpc[g] = 3; // first token -> pair counter 0 (set 0, slot 0)
            }
#ifndef __SYNTHESIS__
            wcnt.assign((size_t)c.n + 1, 0);
            wlr.assign((size_t)c.n + 1, 0);
            for (int g = 0; g < SNBK; g++) gtok[g] = -1;
            st.ep0 = -1; st.ep1 = -1;
#endif
        }
        st.alive = alive_n;
    }

    // column source
    bool in_vld = false, in_tok = false, in_eop = false;
    char_t in_r = 0;
    if (!st.have_meta && st.more)
    {
        if (metas.read_nb(st.m)) st.have_meta = true;
    }
    if (st.col[SL_LOG])
    {
#if SHORT_FILL_LA
#ifndef __SYNTHESIS__
        if (!alive0 && st.alive && st.have_meta && st.qfull && credit) st.arm_blk++;
#endif
#if MUT == 23
        if (st.have_meta && st.qfull && credit) // MUT23: injection allowed in the arm iteration
#else
        if (alive0 && st.have_meta && st.qfull && credit)
#endif
#else
        if (st.have_meta && st.qfull && credit)
#endif
        {
            sw_t w;
            if (rws.read_nb(w))
            {
                st.rw = w;
                st.lq = st.m.lq;
                st.lr = st.m.lr;
                st.have_meta = false;
                in_tok = true;
                in_vld = true;
                in_r = (char_t)st.rw.range(1, 0);
                st.col = 1;
                if (st.sel) st.ic1++;
                else st.ic0++;
                st.sel = ~st.sel;
                st.more = (st.ninj + 1) < st.n;
#ifndef __SYNTHESIS__
                wlr[st.ninj] = st.m.lr;
#endif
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
            if (((blcg >> 16) % 5) == 0) ok = false; // csim: a column bubble (no column this iteration)
        }
#endif
        if (ok && st.col.range(5, 0) == 0)
        {
            sw_t w;
            ok = rws.read_nb(w);
            if (ok) st.rw = w;
        }
        if (ok)
        {
            const ap_uint<6> o = st.col.range(5, 0);
            in_r = (char_t)st.rw.range(2 * o + 1, 2 * o);
            in_vld = st.col < st.lr;
            in_eop = (st.col == SL - 1);
            st.col++;
            if (st.col[SL_LOG])
            {
                // end of slot: latch the pair's lengths and store slot (per set) for its walker job
                const ap_uint<2> pn = (ap_uint<2>)(st.ninj - 1);
#if MUT == 3
                const ap_uint<1> sl = pn[0]; // MUT3: wrong store slot handed to the walker
#else
                const ap_uint<1> sl = pn[1];
#endif
                if (pn[0] == 0) { st.elq0 = st.lq; st.elr0 = st.lr; st.esl0 = sl; }
                else { st.elq1 = st.lq; st.elr1 = st.lr; st.esl1 = sl; }
#ifndef __SYNTHESIS__
                if (pn[0] == 0) st.ep0 = (long)st.ninj - 1;
                else st.ep1 = (long)st.ninj - 1;
#endif
            }
        }
    }

    // ---- pending walker job: write_nb, retried until accepted; a failure sets the sticky drop flag (it travels with
    // this and every later job to the host as tb_i bit 15).
    if (st.jpend)
    {
        sjob_t j = st.jpk;
        j.dr = st.drop;
        bool ok;
#ifndef __SYNTHESIS__
        // csim: emulate the hardware FIFO depth (2). MUT12 (flag positive control): the first attempt of every job
        // fails as if the FIFO were full; the retry must deliver it and the flag must reach the host.
        static bool mfail = true;
        const bool inj = (MUT == 12) && mfail;
        mfail = !mfail;
        if (inj) ok = false;
        else if (st.jset == 0) ok = jobs[0].size() < 2 && jobs[0].write_nb(j);
        else ok = jobs[1].size() < 2 && jobs[1].write_nb(j);
#else
        if (st.jset == 0) ok = jobs[0].write_nb(j);
        else ok = jobs[1].write_nb(j);
#endif
        if (ok) st.jpend = false;
        else st.drop = true;
    }

    // ---- walker job: the pair's eop has left the array (all its pointer columns are stored) -> job from the latch
    if (ep[EPN - 1])
    {
        sjob_t j;
        if (st.jsel == 0) { j.lq = st.elq0; j.lr = st.elr0; j.slot = st.esl0; }
        else { j.lq = st.elq1; j.lr = st.elr1; j.slot = st.esl1; }
        j.dr = false;
#ifndef __SYNTHESIS__
        {
            const long pi = st.jsel == 0 ? st.ep0 : st.ep1;
            if (pi >= 0 && wcnt[pi] != SNBK * wlr[pi])
                fprintf(stderr, "SHORT_STORE_LATE engine %d pair %ld stored %d of %d words at job issue\n", B, pi,
                        wcnt[pi], SNBK * wlr[pi]);
            if (st.jpend) fprintf(stderr, "SHORT_JOB_OVERRUN engine %d pair %ld\n", B, pi);
        }
#endif
        st.jpk = j;
        st.jset = st.jsel;
        st.jsel = ~st.jsel;
        st.jpend = true; // written from the next iteration on (a job comes at most once per SL cycles)
    }

    // ---- array step (round-1 order: shift, then the cells see the entering column at PE 0 in this iteration)
    for (int k = EPN - 1; k > 0; k--)
    {
#pragma HLS unroll
        ep[k] = ep[k - 1];
    }
    ep[0] = in_eop;
    for (int k = SPE - 1; k > 0; k--)
    {
#pragma HLS unroll
        rp[k] = rp[k - 1];
        lref[k] = lref[k - 1];
        tk[k] = tk[k - 1];
    }
    rp[0] = in_vld;
    lref[0] = in_r;
    tk[0] = in_tok;
#if SHORT_FILL_LA
    // lookahead query base of PE k >= 1 for the next iteration (q_cur one iteration ahead): its token next iteration is
    // tk[k - 1] now (post shift). k >= 2: that token never coincides with in_tok (tokens >= SPE apart), so q_next[k] is
    // read before this iteration's load (no in_tok in the cone). k == 1: tk[0] = in_tok, the base is q_ch[1] (loaded below).
    char_t qa_n[SPE];
#pragma HLS array_partition variable = qa_n type = complete
    qa_n[0] = 0;
    for (int k = 1; k < SPE; k++)
    {
#pragma HLS unroll
#if MUT == 2
        const bool tn = tk[k]; // MUT2: query switch one column late
#else
        const bool tn = tk[k - 1];
#endif
#if MUT == 22
        const char_t qn = q_next[k]; // MUT22: PE 1 misses the same-iteration load (stale base for its first pair column)
#else
        const char_t qn = (k == 1) ? q_ch[1] : q_next[k];
#endif
        qa_n[k] = tn ? qn : st.qa[k];
    }
#endif
    if (in_tok)
    {
        for (int k = 0; k < SPE; k++)
        {
#pragma HLS unroll
            q_next[k] = q_ch[k];
        }
        st.qcnt = 0;
        st.qfull = false;
    }
    tbp_t tb[SPE];
    diff_t uin[SPE];
#pragma HLS array_partition variable = tb type = complete
#pragma HLS array_partition variable = uin type = complete
    for (int k = 0; k < SPE; k++)
    {
#pragma HLS unroll
        uin[k] = (k == 0) ? (diff_t)0 : ub[k]; // registered output of PE k-1 (last iteration); row 0: gap constant
    }
#if SHORT_FILL_LA
    // PE 0: original form (its token is in_tok of this iteration), registered scoring
    {
#if MUT == 2
        const char_t qe = q_cur[0]; // MUT2: query switch one column late
#else
        const char_t qe = tk[0] ? q_next[0] : q_cur[0];
#endif
        if (tk[0]) q_cur[0] = q_next[0];
#if MUT == 1
        const diff_t vin = v[0]; // MUT1: no pair-boundary reset
#else
        const diff_t vin = tk[0] ? (diff_t)0 : v[0];
#endif
        diff_t vn, un;
        DiffPE(qe, lref[0], vin, uin[0], smm0, smx0, vn, un, tb[0]);
#if MUT == 8
        v[0] = vn;
#else
        if (rp[0]) v[0] = vn;
#endif
        ub[1] = un;
    }
    // PEs 1..SPE-1: the cone starts at sm[k], v[k] (reset already applied), ub[k]
    for (int k = 1; k < SPE; k++)
    {
#pragma HLS unroll
        diff_t vn, un;
        DiffPESm(st.sm[k], v[k], uin[k], vn, un, tb[k]);
#if MUT == 8
        const diff_t vh = vn; // MUT8: the left state also takes bubble cells
#else
        const diff_t vh = rp[k] ? vn : v[k]; // hold on a bubble (a token column is never a bubble)
#endif
#if MUT == 1
        v[k] = vh; // MUT1: no pair-boundary reset
#elif MUT == 20
        v[k] = tk[k] ? (diff_t)0 : vh; // MUT20: reset from this PE's token (one column late)
#else
        v[k] = tk[k - 1] ? (diff_t)0 : vh; // the next column is the first of a pair -> left state 0
#endif
        if (k + 1 < SPE) ub[k + 1] = un;
    }
    // next iteration's score per PE (from the registered scoring; see the header for the arm-iteration guard)
    for (int k = 1; k < SPE; k++)
    {
#pragma HLS unroll
#if MUT == 21
        const char_t rn = lref[k]; // MUT21: the next column's reference base taken from the wrong PE
#else
        const char_t rn = lref[k - 1];
#endif
        st.sm[k] = (qa_n[k] == rn) ? smm0 : smx0;
        st.qa[k] = qa_n[k];
    }
#else
    for (int k = 0; k < SPE; k++)
    {
#pragma HLS unroll
#if MUT == 2
        const char_t qe = q_cur[k]; // MUT2: query switch one column late
#else
        const char_t qe = tk[k] ? q_next[k] : q_cur[k];
#endif
        if (tk[k]) q_cur[k] = q_next[k];
#if MUT == 1
        const diff_t vin = v[k]; // MUT1: no pair-boundary reset
#else
        const diff_t vin = tk[k] ? (diff_t)0 : v[k];
#endif
        diff_t vn, un;
        DiffPE(qe, lref[k], vin, uin[k], st.smm, st.smx, vn, un, tb[k]);
#if MUT == 8
        v[k] = vn; // MUT8: the left state also takes bubble cells
#else
        if (rp[k]) v[k] = vn;
#endif
        if (k + 1 < SPE) ub[k + 1] = un;
    }
#endif

    // query chain (next pair), one base per cycle from the injection cycle on
    if (!st.qfull)
    {
        if (st.qleft == 0)
        {
            sw_t w;
            if (qws.read_nb(w)) { st.qw = w; st.qleft = 64; }
        }
        if (st.qleft > 0)
        {
            // forward order: base 0 enters at the top end and ends at PE 0 after SPE shifts
            for (int k = 0; k < SPE - 1; k++)
            {
#pragma HLS unroll
                q_ch[k] = q_ch[k + 1];
            }
            q_ch[SPE - 1] = (char_t)st.qw.range(1, 0);
            st.qw >>= 2;
            st.qleft--;
            st.qfull = (st.qcnt == SPE - 1);
            st.qcnt++;
        }
    }

    // deskew + store (row 32g + r delayed by 31 - r)
    for (int k = 0; k < SPE; k++)
    {
#pragma HLS unroll
        dly[k] = (dly[k] << 2) | (ap_uint<2 * SG>)tb[k];
    }
    for (int g = 0; g < SNBK; g++)
    {
#pragma HLS unroll
        const int top = SG * g + SG - 1;
        bw_t w = 0;
        for (int r = 0; r < SG; r++)
        {
#pragma HLS unroll
            const int k = SG * g + r;
            const int D = SG - 1 - r;
            w.range(2 * r + 1, 2 * r) = (D == 0) ? tb[k] : (tbp_t)dly[k].range(2 * D + 1, 2 * D);
        }
        if (rp[top])
        {
            ap_uint<SL_LOG> c = gcol[g];
            ap_uint<2> pc = gpc[g];
            if (tk[top]) { c = 0; pc++; }
            const ap_uint<SL_LOG + 1> a = ((ap_uint<SL_LOG + 1>)pc[1] << SL_LOG) | (ap_uint<SL_LOG + 1>)c;
            if (pc[0] == 0) mem[0][g][a] = w;
            else mem[1][g][a] = w;
            gcol[g] = c + 1;
            gpc[g] = pc;
#ifndef __SYNTHESIS__
            if (tk[top]) gtok[g]++;
            if (gtok[g] >= 0 && gtok[g] < (long)wcnt.size()) wcnt[gtok[g]]++;
#endif
        }
    }

    // walker column reads (one per set per cycle)
    for (int s = 0; s < 2; s++)
    {
#pragma HLS unroll
        if (st.rs[s].c >= 0)
        {
            const ap_uint<SL_LOG + 1> a = ((ap_uint<SL_LOG + 1>)st.rs[s].slot << SL_LOG) | (ap_uint<SL_LOG + 1>)(st.rs[s].c & (SL - 1));
            bw_t b[SNBK];
#pragma HLS array_partition variable = b type = complete
            for (int g = 0; g < SNBK; g++)
            {
#pragma HLS unroll
                b[g] = mem[s][g][a];
            }
            const ap_uint<4> g = st.rs[s].g;
            spkt_t p;
            p.w = ((win_t)b[g] << (2 * SG)) | (win_t)(g == 0 ? (bw_t)0 : b[g - 1]);
            p.ep = st.rs[s].ep;
#ifndef __SYNTHESIS__
            if (words[s].size() >= 8) continue; // csim: emulate the hardware FIFO depth (8)
#endif
            if (words[s].write_nb(p)) st.rs[s].c--;
        }
    }
#if SHORT_FILL_CR
    {
        // next iteration's slot credit from this iteration's final counter values (= next iteration's registered ones)
        const ap_uint<3> outn = st.sel ? (ap_uint<3>)(st.ic1 - st.dc1) : (ap_uint<3>)(st.ic0 - st.dc0);
#if MUT == 4
        st.credit = outn <= 2; // MUT4: credit one pair short
#else
        st.credit = outn <= 1;
#endif
    }
#endif
    return st.alive; // csim stepper only (a call's fill work is done when it goes idle)
}

#ifndef __SYNTHESIS__
// csim: poison every register that is not control (don't-care until a valid column / token reaches it). Called at
// power-on and at every call arm: in hardware these hold whatever the previous call left.
template <int B>
static void FillPoison(FillSt &st)
{
    static unsigned plcg = 4242u + B;
    auto nx = [&]() { plcg = plcg * 1103515245u + 12345u; return plcg >> 8; };
    for (int k = 0; k < SPE; k++)
    {
        st.q_cur[k] = nx(); st.q_next[k] = nx(); st.lref[k] = nx(); st.v[k] = nx(); st.ub[k] = nx();
        st.dly[k] = ((ap_uint<2 * SG>)nx() << 32) | nx();
    }
    for (int g = 0; g < SNBK; g++) st.gcol[g] = nx();
#if SHORT_FILL_LA
    for (int k = 0; k < SPE; k++) { st.qa[k] = nx(); st.sm[k] = (diff_sm_t)(int)(nx() & 15); }
#endif
    st.smm = nx(); st.smx = nx();
    st.elq0 = nx(); st.elr0 = nx(); st.elq1 = nx(); st.elr1 = nx(); st.esl0 = nx() & 1; st.esl1 = nx() & 1;
}
#endif

// Power-on state of the free-running fill (once; there is no per-call init: a call arms through the call command).
// Only control is reset; q_ch (query staging, synchronised by qcnt / qleft) and the data registers are don't-care.
template <int B>
static void FillPowerOn(FillSt &st)
{
#pragma HLS inline
    st.n = 0; st.alive = false; st.more = false; st.ninj = 0; st.ndone = 0; st.col = SL;
    st.lq = 0; st.lr = 0; st.have_meta = false;
    st.rw = 0; st.qw = 0; st.qleft = 0; st.qcnt = 0; st.qfull = false;
    st.dc0 = 0; st.dc1 = 0; st.ic0 = 0; st.ic1 = 0; st.sel = 0; st.jsel = 0;
    st.jpend = false; st.jset = 0; st.drop = false;
#if SHORT_FILL_CR
    st.credit = true; // sel 0, ic = dc = 0
#endif
    st.jpk.lq = 0; st.jpk.lr = 0; st.jpk.slot = 0; st.jpk.dr = false;
    for (int s = 0; s < 2; s++) { st.rs[s].g = 0; st.rs[s].c = -1; st.rs[s].slot = 0; st.rs[s].ep = 0; }
    for (int k = 0; k < SPE; k++)
    {
#pragma HLS unroll
        st.rp[k] = false; st.tk[k] = false;
    }
    for (int k = 0; k < EPN; k++)
    {
#pragma HLS unroll
        st.ep[k] = false;
    }
    for (int g = 0; g < SNBK; g++)
    {
#pragma HLS unroll
        st.gpc[g] = 3;
    }
#ifndef __SYNTHESIS__
    st.ep0 = -1; st.ep1 = -1; st.arm_blk = 0;
    for (int k = 0; k < SPE; k++) { st.q_ch[k] = (k * 7 + B) & 3; }
    FillPoison<B>(st);
#endif
}

// ------------------------------------------------------------------------------------------------------ walker
// Walker v2 (swg_short3 form, 2-bit pointers): free-running hls::task, call-agnostic (serves jobs as they come; the
// epoch never resets). Window columns are kept ALIGNED: a packet (rows lo .. lo+63 of one column) is stored shifted left
// by 2 (63 - rr), so the current row's pointer is always the top 2 bits of A0 (no read mux); a move up shifts every
// buffered column left by 2; a move left pops A0 <- A1 <- A2. A packet only lands in a register (aligned by the
// registered rr, plus 2 more bits if this cycle's step moves up); the step uses registered columns only. Codes (= raw
// pointer, DP-HLS nav): 1 left (c-1), 2 diag, 3 up (r-1). Stop after the code at r == 0 or c == 0.
struct WalkSt
{
    ap_uint<2> phase;    // 0 idle, 1 request, 2 step
    ap_int<11> r, c;
    ap_uint<6> rr;       // r - lo (window row of the current cell, 1..63 while stepping)
    win_t A0, A1, A2;    // aligned columns c, c-1, c-2 (current row at bits 127:126)
    ap_uint<2> nv;       // buffered columns (0..3)
    ep_t ep;
    ap_uint<1> slot;
    ap_uint<64> acc;
    ln_t len;
    ln_t lq, lr;
    bool dr;             // the job's drop flag (to the last record)
#if SHORT_WALK_LA
    bool rz, cz;         // r == 0, c == 0 (kept one step ahead)
    bool lq31;           // (len & 31) == 31: the next code completes a 32-code record
#endif
#if SHORT_WALK_STG
    bool sv;             // stage holds a packet
    win_t sw;            // staged packet, aligned for the rr before the last step
    bool su;             // the last step moved up (sw needs 2 more bits of shift for the registered rr)
#endif
};

static inline void WalkPowerOn(WalkSt &w)
{
#pragma HLS inline
#if SHORT_WALK_NORST
    w.phase = 0; w.nv = 0; w.ep = 0;
#if SHORT_WALK_STG
    w.sv = false;
#endif
#ifndef __SYNTHESIS__
    // csim: data registers are don't-care until written (job start / request / packet landing)
    static unsigned wlcg = 99u;
    auto nx = [&]() { wlcg = wlcg * 1103515245u + 12345u; return wlcg >> 8; };
    w.r = nx(); w.c = nx(); w.rr = nx(); w.slot = nx() & 1; w.acc = ((ap_uint<64>)nx() << 32) | nx();
    w.len = nx(); w.lq = nx(); w.lr = nx(); w.dr = nx() & 1;
    for (int i = 0; i < 4; i++) { w.A0.range(32 * i + 31, 32 * i) = nx(); w.A1.range(32 * i + 31, 32 * i) = nx(); w.A2.range(32 * i + 31, 32 * i) = nx(); }
#if SHORT_WALK_LA
    w.rz = nx() & 1; w.cz = nx() & 1; w.lq31 = nx() & 1;
#endif
#if SHORT_WALK_STG
    for (int i = 0; i < 4; i++) w.sw.range(32 * i + 31, 32 * i) = nx();
    w.su = nx() & 1;
#endif
#endif
#else
    w.phase = 0; w.r = 0; w.c = 0; w.rr = 0; w.A0 = 0; w.A1 = 0; w.A2 = 0; w.nv = 0; w.ep = 0; w.slot = 0; w.acc = 0;
    w.len = 0; w.lq = 0; w.lr = 0; w.dr = false;
#if SHORT_WALK_LA
    w.rz = true; w.cz = true; w.lq31 = false;
#endif
#if SHORT_WALK_STG
    w.sv = false; w.sw = 0; w.su = false;
#endif
#endif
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
            w.r = (ap_int<11>)j.lq - 1; w.c = (ap_int<11>)j.lr - 1; w.lq = j.lq; w.lr = j.lr; w.slot = j.slot;
            w.dr = j.dr; w.acc = 0; w.len = 0; w.phase = 1;
#if SHORT_WALK_LA
            w.rz = j.lq == 1; w.cz = j.lr == 1; w.lq31 = false;
#endif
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
#if SHORT_WALK_STG && MUT != 26
            w.sv = false; // (MUT26: the stage survives the window restart)
#endif
            w.phase = 2;
        }
    }
    else
    {
        // ---- step from registered state only
        const ap_uint<2> code = (ap_uint<2>)w.A0.range(127, 126);
        const bool mv_up = code != 1;
        const bool mv_left = code != 3;
#if SHORT_WALK_LA
        const bool stop = w.rz || w.cz;
#else
        const bool stop = w.r == 0 || w.c == 0;
#endif
        const ln_t len1 = w.len + 1;
        const ap_uint<64> acc1 = (w.acc >> 2) | ((ap_uint<64>)code << 62);
#if SHORT_WALK_LA
        const bool emit = stop || w.lq31;
#else
        const bool emit = stop || ((len1 & (CPW - 1)) == 0);
#endif
        const bool room = !emit || (!out.full() && (!stop || !done.full()));
        const bool adv = (w.nv != 0) && (!mv_left || w.nv >= 2 || stop) && room;
        const bool up = adv && mv_up && !stop;
        const bool left = adv && mv_left && !stop;
#if MUT == 5
        const bool restart = false; // MUT5 removes the window restart
#else
        const bool restart = up && (w.rr == 1); // r - 1 == lo
#endif
#if SHORT_WALK_STG
        // ---- stage -> window: the staged packet is aligned for the registered rr; one more code on a move up
        const ap_uint<2> nvc = left ? (ap_uint<2>)(w.nv - 1) : w.nv; // buffered after this step
        const bool drain = w.sv && nvc != 3;
        // sw is aligned for the rr before the last step; su (registered) and up (this step) add 2 bits each
        const win_t ain = w.su ? (up ? (win_t)(w.sw << 4) : (win_t)(w.sw << 2)) : (up ? (win_t)(w.sw << 2) : w.sw);
        // ---- packet in -> stage: aligned by the rr this step leaves (the 64-position shift ends at the stage register)
        bool got = false;
        win_t sin = 0;
        if (!w.sv || w.nv != 3) // nv < 3: the stage drains this step
        {
            spkt_t k;
#if MUT == 6
            if (words.read_nb(k)) // MUT6: no epoch check (stale packets accepted)
#else
            if (words.read_nb(k) && k.ep == w.ep)
#endif
            {
                got = true;
                sin = k.w << (2 * (63 - (int)w.rr)); // aligned for the registered rr; this step's up goes to su
            }
        }
        // ---- buffer update
        win_t n0 = w.A0, n1 = w.A1, n2 = w.A2;
        if (left) { n0 = w.A1; n1 = w.A2; }
        if (up) { n0 <<= 2; n1 <<= 2; n2 <<= 2; }
        if (drain)
        {
            if (nvc == 0) n0 = ain;
            else if (nvc == 1) n1 = ain;
            else n2 = ain;
        }
        w.A0 = n0; w.A1 = n1; w.A2 = n2;
        w.nv = drain ? (ap_uint<2>)(nvc + 1) : nvc;
        if (got)
        {
            w.sw = sin; w.sv = true;
#if MUT == 13
            w.su = false; // MUT13: alignment ignores this cycle's move up
#else
            w.su = up;
#endif
        }
        else if (drain) w.sv = false;
        else if (w.sv)
        {
#if MUT != 29
            if (w.su) w.sw = (win_t)(w.sw << 2); // waiting: fold the pending shift (MUT29: dropped)
#endif
            w.su = up;
        }
#else
        // ---- packet in: aligned by the rr this step leaves (registered rr, one more code on a move up)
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
                const win_t a0 = k.w << (2 * (63 - (int)w.rr));
#if MUT == 13
                ain = a0; // MUT13: alignment ignores this cycle's move up
#else
                ain = up ? (win_t)(a0 << 2) : a0;
#endif
            }
        }
        // ---- buffer update
        win_t n0 = w.A0, n1 = w.A1, n2 = w.A2;
        if (left) { n0 = w.A1; n1 = w.A2; }
        if (up) { n0 <<= 2; n1 <<= 2; n2 <<= 2; }
        if (got)
        {
            if (nvc == 0) n0 = ain;
            else if (nvc == 1) n1 = ain;
            else n2 = ain;
        }
        w.A0 = n0; w.A1 = n1; w.A2 = n2;
        w.nv = got ? (ap_uint<2>)(nvc + 1) : nvc;
#endif
        if (adv)
        {
            w.acc = acc1;
            w.len = len1;
            if (emit)
            {
                sout_t o; o.d = acc1; o.len = len1; o.last = stop; o.lq = w.lq; o.lr = w.lr; o.dr = w.dr;
                out.write_nb(o); // room checked above
            }
            if (stop)
            {
                done.write_nb(true); // room checked above
                w.phase = 0;
            }
#if SHORT_WALK_LA
#if MUT == 24
            if (up) w.rz = w.r == 0; // MUT24: stale flag (tests r before the decrement)
#else
            if (up) w.rz = w.r == 1;
#endif
            if (left) w.cz = w.c == 1;
#if MUT == 25
            w.lq31 = (len1 & (CPW - 1)) == CPW - 2; // MUT25: emit flag one code early
#else
            w.lq31 = (len1 & (CPW - 1)) == CPW - 1;
#endif
#endif
            if (up) { w.r--; w.rr--; }
            if (left) w.c--;
            if (restart) w.phase = 1;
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
static void LoaderQ(const ap_uint<FAST_BEAT_BITS> *querys, int n_kb, hls::stream<sw_t> (&qws)[N_BLOCKS])
{
#pragma HLS inline off
    const int QB = MAX_QUERY_LENGTH / 64;
#if SHORT_PK_IN
    // the batch's SHORT_QIN beats are read in one burst loop into qbuf (a conditional read inside the expand loop loses
    // the m_axi burst inference), then expanded 4 words per beat from a held beat shifted down 128 bits per word
    ap_uint<FAST_BEAT_BITS> hq = 0;
    ap_uint<FAST_BEAT_BITS> qbuf[SHORT_QIN];
#if SHORT_PK_LUTRAM
#pragma HLS bind_storage variable = qbuf type = ram_s2p impl = lutram
#endif
#endif
LdQ:
    for (int kb = 0; kb < n_kb; kb++)
    {
#pragma HLS loop_tripcount min = 64 max = 64
#if SHORT_PK_IN
    LdQRd:
        for (int t = 0; t < SHORT_QIN; t++)
        {
#pragma HLS pipeline II = 1
            qbuf[t] = querys[kb * SHORT_QIN + t];
        }
#endif
    LdQBurst:
        for (int i = 0; i < N_BLOCKS * QB; i++) // one burst per batch: block-major, pair b at beats [b*QB, (b+1)*QB)
        {
#pragma HLS pipeline II = 1
#if SHORT_PK_IN
            const ap_uint<FAST_BEAT_BITS> w = ((i & 3) == 0) ? qbuf[i >> 2] : hq;
#if MUT == 41
            qws[i / QB].write((sw_t)w.range(511, 384)); // MUT41: words of a beat taken high first
            hq = w << 128;
#else
            qws[i / QB].write((sw_t)w.range(127, 0));
            hq = w >> 128;
#endif
#else
            qws[i / QB].write(Pack64(querys[kb * N_BLOCKS * QB + i]));
#endif
        }
    }
}

static void LoaderR(const ap_uint<FAST_BEAT_BITS> *references, const idx_t *ql, const idx_t *rl, int n_kb,
                    diff_sm_t smm, diff_sm_t smx, hls::stream<scmd_t> (&cmds)[N_BLOCKS],
#if SHORT_GA_MERGE
                    hls::stream<cnt_t> (&mcmds)[N_BLOCKS],
#endif
                    hls::stream<sw_t> (&rws)[N_BLOCKS], hls::stream<smeta_t> (&metas)[N_BLOCKS])
{
#pragma HLS inline off
    const int RB = MAX_REFERENCE_LENGTH / 64;
LdCmd:
    for (int b = 0; b < N_BLOCKS; b++) // the call command arms each free-running fill (count, scoring)
    {
#pragma HLS pipeline II = 1
        scmd_t c;
        c.n = (cnt_t)n_kb;
        c.smm = smm;
        c.smx = smx;
        cmds[b].write(c);
    }
#if SHORT_GA_MERGE
LdMCmd:
    for (int b = 0; b < N_BLOCKS; b++) // the engines' merge tasks: pairs of this call (own loop: LdCmd's write
    {                                  // handshake stays the base one; round 3 OOC had both in one loop at -0.087)
#pragma HLS pipeline II = 1
        mcmds[b].write((cnt_t)n_kb);
    }
#endif
    idx_t lq[LKC * N_BLOCKS], lr[LKC * N_BLOCKS];
#if SHORT_PK_IN
    ap_uint<FAST_BEAT_BITS> hr = 0; // held reference beat; the batch's beats are burst-read into rbuf first (as LoaderQ)
    ap_uint<FAST_BEAT_BITS> rbuf[SHORT_RIN];
#if SHORT_PK_LUTRAM
#pragma HLS bind_storage variable = rbuf type = ram_s2p impl = lutram
#endif
#endif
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
                metas[b].write(m);
            }
#if SHORT_PK_IN
        LdRRd:
            for (int t = 0; t < SHORT_RIN; t++)
            {
#pragma HLS pipeline II = 1
                rbuf[t] = references[(k0 + k) * SHORT_RIN + t];
            }
#endif
        LdRBurst:
            for (int i = 0; i < N_BLOCKS * RB; i++)
            {
#pragma HLS pipeline II = 1
#if SHORT_PK_IN
                const ap_uint<FAST_BEAT_BITS> w = ((i & 3) == 0) ? rbuf[i >> 2] : hr;
                rws[i / RB].write((sw_t)w.range(127, 0));
                hr = w >> 128;
#else
                rws[i / RB].write(Pack64(references[(k0 + k) * N_BLOCKS * RB + i]));
#endif
            }
        }
    }
}

typedef ap_uint<FAST_BEAT_BITS> beat_t;
typedef ap_uint<32 * N_BLOCKS> sij_t; // engine b: bits [32b, 32b+16) = tb_i, [32b+16, 32b+32) = tb_j

// Gather (no AXI): per batch, all engines' paths (walker kb & 1) in parallel, the ij record from the last records
// (tb_i = Lq - 1 with the drop flag in bit 15, tb_j = Lr - 1), then a fixed FAST_TB_BEATS beats (codes past the path
// are 0 = the terminating 0; the host stops at code 0).
#if SHORT_GA_MERGE
static void Gather(int n_kb, hls::stream<sout_t> (&mrg)[N_BLOCKS], hls::stream<beat_t> &beats, hls::stream<sij_t> &ijs)
#else
static void Gather(int n_kb, hls::stream<sout_t> (&outs)[N_BLOCKS][2], hls::stream<beat_t> &beats,
                   hls::stream<sij_t> &ijs)
#endif
{
#pragma HLS inline off
    ap_uint<64> pb[N_BLOCKS][PW];
    ln_t len[N_BLOCKS];
    ln_t ti[N_BLOCKS], tj[N_BLOCKS];
    bool dr[N_BLOCKS];
#pragma HLS array_partition variable = pb type = complete dim = 1
#if SHORT_PK_OUT && N_BLOCKS < 8
#pragma HLS array_partition variable = pb type = cyclic factor = SHORT_PKF dim = 2
#endif
#pragma HLS array_partition variable = len type = complete
#pragma HLS array_partition variable = ti type = complete
#pragma HLS array_partition variable = tj type = complete
#pragma HLS array_partition variable = dr type = complete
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
#pragma HLS loop_tripcount min = 12 max = 12
            bool a = true;
            for (int b = 0; b < N_BLOCKS; b++)
            {
#pragma HLS unroll
                const bool f0 = fin[b]; // registered (start of iteration)
                if (!f0)
                {
                    sout_t o;
#if SHORT_GA_MERGE
                    const bool got = mrg[b].read_nb(o); // pair order and the last-record shift: the engine's merge task
#else
                    const bool got = (kb & 1) ? outs[b][1].read_nb(o) : outs[b][0].read_nb(o);
#endif
                    if (got)
                    {
                        ap_uint<64> d = o.d;
                        if (o.last)
                        {
#if !SHORT_GA_MERGE
                            const ap_uint<5> r = o.len.range(4, 0);
                            if (r != 0) d >>= (64 - 2 * (int)r);
#endif
                            len[b] = o.len;
                            ti[b] = o.lq - 1;
                            tj[b] = o.lr - 1;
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
            // tb_i bit 15 = the fill's sticky drop flag (host sees a negative tb_i -> mismatch; the card script stops)
            ij.range(32 * b + 15, 32 * b) = (ap_uint<16>)ti[b] | (dr[b] ? (ap_uint<16>)0x8000 : (ap_uint<16>)0);
            ij.range(32 * b + 31, 32 * b + 16) = (ap_uint<16>)tj[b];
        }
        ijs.write(ij);
#if SHORT_PK_OUT
    // SHORT_PK_OUT: beat t, lane l (64 b) = path word w = t * (8 / N_BLOCKS) + l / N_BLOCKS of engine l % N_BLOCKS,
    // zero when the word is past the path (w * 32 >= len; pb holds the previous pair's words there). The last word is
    // right-aligned by the merge (zeros above the path), so the first code past the path is 0 = the terminator.
    GaBeats:
        for (int t = 0; t < SHORT_TBB; t++)
        {
#pragma HLS pipeline II = 1
            beat_t beat = 0;
            for (int l = 0; l < 8; l++)
            {
#pragma HLS unroll
                const int b = l % N_BLOCKS;
                const int w = t * (8 / N_BLOCKS) + l / N_BLOCKS;
                const ap_uint<64> wd = pb[b][w];
#if MUT == 40
                const bool in = true; // MUT40: no mask past the path (stale words of the previous pair leak)
#else
                const bool in = (ap_uint<10>)(w * CPW) < len[b];
#endif
                beat.range(64 * l + 63, 64 * l) = in ? wd : (ap_uint<64>)0;
            }
            beats.write(beat);
        }
#else
    GaBeats:
        for (int t = 0; t < FAST_TB_BEATS; t++)
        {
#pragma HLS pipeline II = 1
            beat_t beat = 0;
            for (int b = 0; b < N_BLOCKS; b++)
            {
#pragma HLS unroll
                const ap_uint<64> wd = pb[b][(t * RPB) / CPW];
                for (int k = 0; k < RPB; k++)
                {
#pragma HLS unroll
                    const int idx = t * RPB + k;
                    const int o = (idx & (CPW - 1));
                    ap_uint<8> code = (idx < (int)len[b]) ? (ap_uint<8>)wd.range(2 * o + 1, 2 * o) : (ap_uint<8>)0;
                    beat.range(8 * (k * N_BLOCKS + b) + 7, 8 * (k * N_BLOCKS + b)) = code;
                }
            }
            beats.write(beat);
        }
#endif
    }
}

// AxiW: the only gmem2 user. Per chunk of LKC batches: LKC * FAST_TB_BEATS contiguous beats (one burst train), then
// tb_is / tb_js of the chunk (one burst each).
#if SHORT_AXIW_WIDE
// SHORT_AXIW_WIDE: per chunk of SHORT_LKA batches, the beats as before, then tb_is / tb_js as SHORT_BPC whole 512-bit
// beats each (lane l of beat j = entry 32 j + l, the idx_t byte layout). The chunk's ij records are kept as whole
// words in SHORT_IJB LUTRAM banks (bank = batch % SHORT_IJB, address = batch / SHORT_IJB), so a beat is SHORT_IJB
// parallel reads at one address: no 16-bit lane placement and no wide register file behind the loop's stall enable.
#define SHORT_IJB (32 / N_BLOCKS)
static void AxiW(int n_kb, hls::stream<beat_t> &beats, hls::stream<sij_t> &ijs, beat_t *tb_streams, ap_uint<512> *tb_is,
                 ap_uint<512> *tb_js)
{
#pragma HLS inline off
    sij_t ijb[SHORT_LKA];
#pragma HLS array_partition variable = ijb type = cyclic factor = SHORT_IJB
#pragma HLS bind_storage variable = ijb type = ram_s2p impl = lutram
AwChunk:
    for (int k0 = 0; k0 < n_kb; k0 += SHORT_LKA)
    {
#pragma HLS loop_tripcount min = 8 max = 8
        const int nk = (n_kb - k0 < SHORT_LKA) ? n_kb - k0 : SHORT_LKA;
    AwBeats:
        for (int i = 0; i < nk * SHORT_TBB; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = SHORT_LKA * SHORT_TBB max = SHORT_LKA * SHORT_TBB
            if ((i % SHORT_TBB) == 0) ijb[i / SHORT_TBB] = ijs.read();
            tb_streams[k0 * SHORT_TBB + i] = beats.read();
        }
        const int w0 = (k0 / SHORT_LKA) * SHORT_BPC;
    AwTiW:
        for (int j = 0; j < SHORT_BPC; j++)
        {
#pragma HLS pipeline II = 1
            ap_uint<512> wi, wj;
            for (int q = 0; q < SHORT_IJB; q++)
            {
#pragma HLS unroll
                const sij_t ij = ijb[j * SHORT_IJB + q];
                for (int b = 0; b < N_BLOCKS; b++)
                {
#pragma HLS unroll
#if MUT == 30
                    const int l = (q * N_BLOCKS + b + 1) % 32; // MUT30: lanes off by one
#else
                    const int l = q * N_BLOCKS + b;
#endif
                    wi.range(16 * l + 15, 16 * l) = ij.range(32 * b + 15, 32 * b);
                    wj.range(16 * l + 15, 16 * l) = ij.range(32 * b + 31, 32 * b + 16);
                }
            }
            tb_is[w0 + j] = wi;
            tb_js[w0 + j] = wj;
        }
    }
}
#else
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
        for (int i = 0; i < nk * SHORT_TBB; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = LKC * SHORT_TBB max = LKC * SHORT_TBB
            if ((i % SHORT_TBB) == 0)
            {
                const sij_t ij = ijs.read();
                const int k = i / SHORT_TBB;
                for (int b = 0; b < N_BLOCKS; b++)
                {
#pragma HLS unroll
                    tib[k * N_BLOCKS + b] = (idx_t)(short)(ap_uint<16>)ij.range(32 * b + 15, 32 * b);
                    tjb[k * N_BLOCKS + b] = (idx_t)(short)(ap_uint<16>)ij.range(32 * b + 31, 32 * b + 16);
                }
            }
            tb_streams[k0 * SHORT_TBB + i] = beats.read();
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
#endif

#if SHORT_GA_MERGE
// ------------------------------------------------------------------------------------------------------ merge
// Per-engine output merge (free-running): pair p of a call is on walker set p & 1 (the fill starts every call at set 0),
// so read set s until its last record, then the other set; the call's pair count comes from LoaderR (read while idle).
// Two stages so no long cone: (1) read the next record of the current set into a holding register (control from
// registered flags only: act = pairs left in this call, hv = holding valid), (2) write the holding register out, the
// last record right-aligned (the 32-position shift starts at the register).
struct MergeSt { cnt_t rem; ap_uint<1> s; bool act; bool hv; sout_t h; };
static inline void MergePowerOn(MergeSt &m)
{
#pragma HLS inline
    m.rem = 0; m.s = 0; m.act = false; m.hv = false;
}
static bool MergeIter(MergeSt &m, hls::stream<cnt_t> &mcmd, hls::stream<sout_t> (&outs)[2], hls::stream<sout_t> &mo)
{
#pragma HLS inline
    const bool busy = m.act || m.hv;
    // (2) holding register -> output
    bool wr = false;
    if (m.hv && !mo.full())
    {
        sout_t o = m.h;
        if (o.last)
        {
#if MUT != 28
            const ap_uint<5> r = o.len.range(4, 0); // (MUT28: no right-alignment of the last record)
            if (r != 0) o.d >>= (64 - 2 * (int)r);
#endif
        }
        mo.write_nb(o); // room checked above
        wr = true;
    }
    // (1) input -> holding register
    bool got = false;
    if (!m.act)
    {
        cnt_t n;
        if (mcmd.read_nb(n))
        {
            m.rem = n;
            m.act = n != 0;
#if MUT != 27
            m.s = 0; // (MUT27: the set toggle is not reset per call)
#endif
        }
    }
    else if (!m.hv || wr)
    {
        sout_t o;
        got = m.s ? outs[1].read_nb(o) : outs[0].read_nb(o);
        if (got)
        {
            m.h = o;
            if (o.last)
            {
                m.s = ~m.s;
                m.act = m.rem != 1;
                m.rem--;
            }
        }
    }
    if (got) m.hv = true;
    else if (wr) m.hv = false;
    return busy;
}
template <int B>
static void MergeTask(hls::stream<cnt_t> &mcmd, hls::stream<sout_t> (&outs)[2], hls::stream<sout_t> &mo)
{
    MergeSt m;
    MergePowerOn(m);
#if SHORT_FSM_TIE
    ap_wait_n(4 * B + 4);
#endif
MergeLoop:
    for (;;)
    {
#pragma HLS pipeline II = 1
        MergeIter(m, mcmd, outs, mo);
    }
}
#endif

// ------------------------------------------------------------------------------------------------------ engines
// Free-running fill (hls::task under synthesis): power-on init, then one FillIter per cycle forever. No per-call
// start / done, no loop exit, no blocking I/O, so the pipeline has no stall / enable net.
template <int B>
static void FillTask(hls::stream<scmd_t> &cmd, hls::stream<sw_t> &qws, hls::stream<sw_t> &rws, hls::stream<smeta_t> &metas,
                     hls::stream<sreq_t> (&req)[2], hls::stream<spkt_t> (&words)[2], hls::stream<sjob_t> (&jobs)[2],
                     hls::stream<bool> (&done)[2])
{
    FillSt st;
#pragma HLS array_partition variable = st.q_cur type = complete
#pragma HLS array_partition variable = st.q_next type = complete
#pragma HLS array_partition variable = st.q_ch type = complete
#pragma HLS array_partition variable = st.lref type = complete
#pragma HLS array_partition variable = st.rp type = complete
#pragma HLS array_partition variable = st.tk type = complete
#pragma HLS array_partition variable = st.ep type = complete
#pragma HLS array_partition variable = st.v type = complete
#pragma HLS array_partition variable = st.ub type = complete
#pragma HLS array_partition variable = st.dly type = complete
#pragma HLS array_partition variable = st.gcol type = complete
#pragma HLS array_partition variable = st.gpc type = complete
#pragma HLS array_partition variable = st.rs type = complete
#if SHORT_FILL_LA
#pragma HLS array_partition variable = st.qa type = complete
#pragma HLS array_partition variable = st.sm type = complete
#endif
    FillPowerOn<B>(st);
#if SHORT_FSM_TIE
    ap_wait_n(4 * B + 1);
#endif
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
#if SHORT_FSM_TIE
    ap_wait_n(4 * B + 2 + S);
#endif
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
    static void run(hls::stream<scmd_t> (&cmds)[N_BLOCKS], hls::stream<sw_t> (&qws)[N_BLOCKS], hls::stream<sw_t> (&rws)[N_BLOCKS],
                    hls::stream<smeta_t> (&metas)[N_BLOCKS], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                    hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2] MRG_PARAMS)
    {
#pragma HLS inline
        Engines<B - 1>::run(cmds, qws, rws, metas, req, words, jobs, done, outs MRG_ARGS);
        hls_thread_local hls::task fill_t(FillTask<B>, cmds[B], qws[B], rws[B], metas[B], req[B], words[B], jobs[B], done[B]);
        hls_thread_local hls::task walk0_t(WalkTask<B, 0>, jobs[B][0], req[B][0], words[B][0], outs[B][0], done[B][0]);
        hls_thread_local hls::task walk1_t(WalkTask<B, 1>, jobs[B][1], req[B][1], words[B][1], outs[B][1], done[B][1]);
#if SHORT_GA_MERGE
        hls_thread_local hls::task merge_t(MergeTask<B>, mcmds[B], outs[B], mrg[B]);
#endif
    }
};
template <>
struct Engines<-1>
{
    static void run(hls::stream<scmd_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS],
                    hls::stream<smeta_t> (&)[N_BLOCKS], hls::stream<sreq_t> (&)[N_BLOCKS][2],
                    hls::stream<spkt_t> (&)[N_BLOCKS][2], hls::stream<sjob_t> (&)[N_BLOCKS][2],
                    hls::stream<bool> (&)[N_BLOCKS][2], hls::stream<sout_t> (&)[N_BLOCKS][2] MRG_UNNAMED)
    {
    }
};
#endif

#ifndef __SYNTHESIS__
// csim: step all engine processes iteration by iteration (they have feedback through req / done).
template <int B>
struct CsimEng
{
    static void init(FillSt (&fs)[N_BLOCKS], WalkSt (&ws)[N_BLOCKS][2])
    {
        CsimEng<B - 1>::init(fs, ws);
        static bool pon = false; // the fill and walkers are powered on once; calls arm the fill through the command
        if (!pon) { FillPowerOn<B>(fs[B]); WalkPowerOn(ws[B][0]); WalkPowerOn(ws[B][1]); pon = true; }
    }
    static bool step(FillSt (&fs)[N_BLOCKS], WalkSt (&ws)[N_BLOCKS][2], hls::stream<scmd_t> (&cmds)[N_BLOCKS],
                     hls::stream<sw_t> (&qws)[N_BLOCKS], hls::stream<sw_t> (&rws)[N_BLOCKS],
                     hls::stream<smeta_t> (&metas)[N_BLOCKS], hls::stream<sreq_t> (&req)[N_BLOCKS][2],
                     hls::stream<spkt_t> (&words)[N_BLOCKS][2], hls::stream<sjob_t> (&jobs)[N_BLOCKS][2],
                     hls::stream<bool> (&done)[N_BLOCKS][2], hls::stream<sout_t> (&outs)[N_BLOCKS][2] MRG_PARAMS, unsigned &lcg)
    {
        bool any = CsimEng<B - 1>::step(fs, ws, cmds, qws, rws, metas, req, words, jobs, done, outs MRG_ARGS, lcg);
#if SHORT_GA_MERGE
        static MergeSt ms;
        static bool mpon = false;
        if (!mpon) { MergePowerOn(ms); mpon = true; }
#endif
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
#if SHORT_GA_MERGE
            any |= MergeIter(ms, mcmds[B], outs[B], mrg[B]);
#endif
        }
        if (jit == 0) any = true;
        return any;
    }
};
template <>
struct CsimEng<-1>
{
    static void init(FillSt (&)[N_BLOCKS], WalkSt (&)[N_BLOCKS][2]) {}
    static bool step(FillSt (&)[N_BLOCKS], WalkSt (&)[N_BLOCKS][2], hls::stream<scmd_t> (&)[N_BLOCKS], hls::stream<sw_t> (&)[N_BLOCKS],
                     hls::stream<sw_t> (&)[N_BLOCKS], hls::stream<smeta_t> (&)[N_BLOCKS],
                     hls::stream<sreq_t> (&)[N_BLOCKS][2], hls::stream<spkt_t> (&)[N_BLOCKS][2],
                     hls::stream<sjob_t> (&)[N_BLOCKS][2], hls::stream<bool> (&)[N_BLOCKS][2],
                     hls::stream<sout_t> (&)[N_BLOCKS][2] MRG_UNNAMED, unsigned &)
    {
        return false;
    }
};
#endif

static void ShortCore(const ap_uint<FAST_BEAT_BITS> *querys, const ap_uint<FAST_BEAT_BITS> *references, const idx_t *ql,
#if SHORT_AXIW_WIDE
                      const idx_t *rl, diff_sm_t smm, diff_sm_t smx, ap_uint<512> *tb_is, ap_uint<512> *tb_js,
#else
                      const idx_t *rl, diff_sm_t smm, diff_sm_t smx, idx_t *tb_is, idx_t *tb_js,
#endif
                      ap_uint<FAST_BEAT_BITS> *tb_streams, int n_kb)
{
#pragma HLS inline off
#pragma HLS dataflow
#ifdef __SYNTHESIS__
#define SSTATIC hls_thread_local // channels of a region with hls::task
#else
#define SSTATIC static // csim: FIFOs persist across kernel calls, as the hardware FIFOs do (leftover packets!)
#endif
    SSTATIC hls::stream<scmd_t> cmds[N_BLOCKS];
    SSTATIC hls::stream<sw_t> qws[N_BLOCKS], rws[N_BLOCKS];
    SSTATIC hls::stream<smeta_t> metas[N_BLOCKS];
    SSTATIC hls::stream<sreq_t> req[N_BLOCKS][2];
    SSTATIC hls::stream<spkt_t> words[N_BLOCKS][2];
    SSTATIC hls::stream<sjob_t> jobs[N_BLOCKS][2];
    SSTATIC hls::stream<bool> done[N_BLOCKS][2];
    SSTATIC hls::stream<sout_t> outs[N_BLOCKS][2];
    SSTATIC hls::stream<beat_t> beats;
    SSTATIC hls::stream<sij_t> ijs;
#if SHORT_GA_MERGE
    SSTATIC hls::stream<cnt_t> mcmds[N_BLOCKS];
    SSTATIC hls::stream<sout_t> mrg[N_BLOCKS];
#pragma HLS stream variable = mcmds depth = 2
#pragma HLS stream variable = mrg depth = 4
#endif
#pragma HLS stream variable = cmds depth = 2
#pragma HLS stream variable = qws depth = 8
#pragma HLS stream variable = rws depth = 8
#pragma HLS stream variable = metas depth = 4
#pragma HLS stream variable = req depth = 2
#pragma HLS stream variable = words depth = 8
#pragma HLS stream variable = jobs depth = 2
#ifndef SHORT_DONE_DEPTH
#define SHORT_DONE_DEPTH 4
#endif
#ifndef SHORT_OUTS_DEPTH
#define SHORT_OUTS_DEPTH 32 // cosim knob: small values exercise the walker's wait-on-full (out / done)
#endif
#pragma HLS stream variable = done depth = SHORT_DONE_DEPTH
#pragma HLS stream variable = outs depth = SHORT_OUTS_DEPTH
#pragma HLS stream variable = beats depth = 32
#pragma HLS stream variable = ijs depth = 4
    LoaderQ(querys, n_kb, qws);
#if SHORT_GA_MERGE
    LoaderR(references, ql, rl, n_kb, smm, smx, cmds, mcmds, rws, metas);
#else
    LoaderR(references, ql, rl, n_kb, smm, smx, cmds, rws, metas);
#endif
#ifdef __SYNTHESIS__
    Engines<N_BLOCKS - 1>::run(cmds, qws, rws, metas, req, words, jobs, done, outs MRG_ARGS);
#else
    {
        static FillSt fs[N_BLOCKS];
        static WalkSt ws[N_BLOCKS][2];
        static unsigned lcg = 12345;
        CsimEng<N_BLOCKS - 1>::init(fs, ws);
        long rounds = 0;
        while (CsimEng<N_BLOCKS - 1>::step(fs, ws, cmds, qws, rws, metas, req, words, jobs, done, outs MRG_ARGS, lcg))
            if (++rounds > 50000000L) { fprintf(stderr, "SHORT_CSIM_HANG\n"); break; }
        if (getenv("SHORT_CYCLES")) fprintf(stderr, "SHORT_CSIM rounds=%ld n_kb=%d ninj=%d arm_blk=%ld\n", rounds, n_kb, (int)fs[0].ninj, fs[0].arm_blk);
    }
#endif
#if SHORT_GA_MERGE
    Gather(n_kb, mrg, beats, ijs);
#else
    Gather(n_kb, outs, beats, ijs);
#endif
    AxiW(n_kb, beats, ijs, tb_streams, tb_is, tb_js);
#ifndef __SYNTHESIS__
    {
        // csim: every inter-process FIFO must be empty at the end of a call (except the walkers' words FIFOs, where
        // up to 8 packets of the last request legitimately remain; the epoch handles them)
        bool bad = !beats.empty() || !ijs.empty();
        for (int b = 0; b < N_BLOCKS; b++)
        {
            bad |= !cmds[b].empty() || !qws[b].empty() || !rws[b].empty() || !metas[b].empty();
            for (int s = 0; s < 2; s++) bad |= !req[b][s].empty() || !jobs[b][s].empty() || !done[b][s].empty() || !outs[b][s].empty();
#if SHORT_GA_MERGE
            bad |= !mcmds[b].empty() || !mrg[b].empty();
#endif
        }
        if (bad) fprintf(stderr, "SHORT_FIFO_LEFTOVER call n_kb=%d\n", n_kb);
    }
#endif
}

extern "C"
{
    void seq_align_multiple_static(const ap_uint<FAST_BEAT_BITS> (&querys)[FAST_KBM * SHORT_QIN],
                                   const ap_uint<FAST_BEAT_BITS> (&references)[FAST_KBM * SHORT_RIN],
                                   idx_t (&query_lengths)[FAST_KBM * N_BLOCKS],
                                   idx_t (&reference_lengths)[FAST_KBM * N_BLOCKS],
#if SHORT_AXIW_WIDE
                                   const Penalties (&penalties)[FAST_KBM * N_BLOCKS], ap_uint<512> (&tb_is)[SHORT_TBW_BEATS],
                                   ap_uint<512> (&tb_js)[SHORT_TBW_BEATS],
#else
                                   const Penalties (&penalties)[FAST_KBM * N_BLOCKS], idx_t (&tb_is)[FAST_KBM * N_BLOCKS],
                                   idx_t (&tb_js)[FAST_KBM * N_BLOCKS],
#endif
                                   ap_uint<FAST_BEAT_BITS> (&tb_streams)[FAST_KBM * SHORT_TBB], int n_kb)
    {
#if SHORT_PK_IN
        const int PRAGMA_QRY_DEPTH = FAST_KBM * SHORT_QIN;
        const int PRAGMA_REF_DEPTH = FAST_KBM * SHORT_RIN;
#else
        const int PRAGMA_QRY_DEPTH = FAST_KBM * FAST_QBEATS * N_BLOCKS;
        const int PRAGMA_REF_DEPTH = FAST_KBM * FAST_RBEATS * N_BLOCKS;
#endif
        const int PRAGMA_NKB_DEPTH = FAST_KBM * N_BLOCKS;
        const int PRAGMA_TB_DEPTH = FAST_KBM * SHORT_TBB;
#pragma HLS INTERFACE m_axi port = querys bundle = gmem0 offset = slave depth = PRAGMA_QRY_DEPTH
#pragma HLS INTERFACE m_axi port = references bundle = gmem3 offset = slave depth = PRAGMA_REF_DEPTH
#pragma HLS INTERFACE m_axi port = query_lengths bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = reference_lengths bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = penalties bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#if SHORT_AXIW_WIDE
        const int PRAGMA_TBW_DEPTH = SHORT_TBW_BEATS;
#pragma HLS INTERFACE m_axi port = tb_is bundle = gmem2 offset = slave depth = PRAGMA_TBW_DEPTH
#pragma HLS INTERFACE m_axi port = tb_js bundle = gmem2 offset = slave depth = PRAGMA_TBW_DEPTH
#else
#pragma HLS INTERFACE m_axi port = tb_is bundle = gmem2 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = tb_js bundle = gmem2 offset = slave depth = PRAGMA_NKB_DEPTH
#endif
#pragma HLS INTERFACE m_axi port = tb_streams bundle = gmem2 offset = slave depth = PRAGMA_TB_DEPTH
        const Penalties p0 = penalties[0];
        const diff_sm_t smm = DiffSm((int)p0.match, (int)p0.linear_gap);
        const diff_sm_t smx = DiffSm((int)p0.mismatch, (int)p0.linear_gap);
        ShortCore(querys, references, query_lengths, reference_lengths, smm, smx, tb_is, tb_js, tb_streams, n_kb);
    }
}
