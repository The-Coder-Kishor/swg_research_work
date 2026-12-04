/**
 * @file tb_awin.h
 * @brief FAST_ATBWIN: streaming affine (local/global affine, Gotoh FSM) traceback at one step per cycle
 *        (notes/swg_fast/NOTES.md). Adapted from dphls_ioov/include/tb_win.h (FAST_TBWIN, global linear).
 *
 * The store here holds ONE wavefront per word (no FAST_WF2), and a diagonal step consumes two wavefronts, so the
 * reader reads TWO words per cycle (words 2a and 2a+1, the store bound as a 2-port URAM, `ram_2p`): one packet =
 * one wavefront PAIR, exactly the WF2 word of the linear design. The decider's pair bookkeeping is tb_win.h's.
 *
 * Two dataflow processes inside TracebackAWin (`#pragma HLS dataflow`, both `inline off`):
 *  - TbAReader owns the store's read ports. From a requested pair address it streams pairs in descending order at one
 *    per cycle (address clamped at 0), each decoded to 2 x PE_NUM 4-bit pointers in the stock layout ([1:0] H source,
 *    bit 2 I flag, bit 3 D flag; with TB_RELOC the relocated flags nI/nD, decoded by TBMem::Reloc*Cell, so the
 *    TB_RELOC_MUT hooks apply), tagged with the request's epoch. A new request restarts the stream; `done` ends it
 *    with a `last` packet.
 *  - TbADecider keeps a ring of 4 pairs (8 wavefronts, slot = col & 7) of decoded pointers. Each iteration it reads
 *    the three candidate pointers (left / up / diag) from the registered position in parallel with StateMapping of
 *    the current pointer; the navigation then only selects. Affine differences to the linear decider:
 *      * StateMapping is the kernel's FSM (state carried across iterations, `navigation` carried too, as in
 *        TracebackFixedSize); with TB_RELOC the pending INSQ / DELQ states resolve on the arrived cell's pointer.
 *      * AL_NULL (a state switch) does not move: pe / col / ptr are held, only the state changes.
 *      * Branch order = NextAddressFixedSize: edge stop (v_row <= 0 || v_col <= 0, after emitting the code, also on
 *        an AL_NULL), AL_NULL, AL_INS, any other non-move code (AL_END) stops, then up / diag (strip crossing from
 *        PE 0 leaves the step loop: restart request with a new epoch), as the original.
 *      * Path output: FAST_TBOUT=2 (traceback_out[w_id] = code, unpacked), entries >= 2L are not written (the
 *        write-back copies at most 2L rows anyway); tb_len = w_id + 1 as TracebackFixedSize.
 * Request writes only in the outer loop / after the loops; the step loop only reads packets. Stale packets after a
 * restart are dropped by epoch (2 bits, at most one outstanding restart).
 *
 * csim: dataflow processes run sequentially in csim, so (#ifndef __SYNTHESIS__) the decider pumps the reader's
 * per-iteration body itself (as tb_win.h; TBWIN_JITTER = 0..2 reader cycles per decider iteration). The concurrent
 * version is checked by cosim only.
 *
 * Mutation hooks (csim gate only): ATBWIN_MUT_NULL0 (AL_NULL tested after the PE-0 crossing), ATBWIN_MUT_EPOCH (drain
 * ignores the epoch), ATBWIN_MUT_RELOAD (pointer not reloaded after a restart), ATBWIN_MUT_READY (step without the
 * ring-ready check).
 */
#ifndef DP_HLS_TB_AWIN_H
#define DP_HLS_TB_AWIN_H

#include <ap_int.h>
#include <hls_stream.h>
#include "dp_hls_common.h"
#include "frontend.h"
#include "tb_mem.h"

#if !defined(FAST_TBOUT) || FAST_TBOUT != 2 || !(TB_SCHEME == 1 || TB_SCHEME == 2) || defined(TB_PORT_BITS) || TB_TBP_BITS != 4 || defined(TB_LP)
#error "FAST_ATBWIN needs FAST_TBOUT=2, TB_SCHEME 1 or 2, affine 4-bit pointers (TB_TBP_BITS 4), no TB_PORT_BITS / TB_LP"
#endif

#ifndef TBWIN_DEPTH
#define TBWIN_DEPTH 8 // packet FIFO depth
#endif
#define ATBWIN_NPAIRS ((TBMEM_SIZE + 1) / 2)
#define ATBWIN_TBMAX (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH)

// [dphls_swg_lean] ATBWIN_RAW3 (needs TB_RELOC): ring / packet entries are the 3 raw stored bits per cell (bin+reloc:
// the 3-bit code; r3+reloc: {raw bit, trit}); the relocation decode (TBMem::Reloc*Cell, incl. the TB_RELOC_MUT hooks)
// runs after the ring read mux, on the three candidates (off the ptr -> StateMapping -> select recurrence).
#ifdef ATBWIN_RAW3
#if !(defined(TB_RELOC) && TB_RELOC)
#error "ATBWIN_RAW3 needs TB_RELOC"
#endif
#define ATB_EB 3
#else
#define ATB_EB 4
#endif

namespace TbAWin
{
    typedef ap_uint<ATB_EB> rent_t;        // one ring entry
    typedef ap_uint<ATB_EB * PE_NUM> wf_t; // one wavefront: entry of PE p at bits [EB p + EB-1 : EB p]

    /** Ring entry -> stock 4-bit pointer. */
    inline tbp_t DecEnt(const rent_t e)
    {
#pragma HLS inline
#ifdef ATBWIN_RAW3
#if TB_SCHEME == 1
        return TBMem::RelocBinCell((ap_uint<3>)e);
#else
        return TBMem::RelocR3Cell((ap_uint<2>)e.range(1, 0), (bool)e[2]);
#endif
#else
        return (tbp_t)e;
#endif
    }
    typedef ap_uint<2> ep_t;

    struct req_t
    {
        int addr; // pair address (words 2*addr, 2*addr + 1)
        ep_t ep;
        bool done;
#ifdef FAST_ACHASE
        ap_uint<6> ck; // [dphls_swg_chase] logical strip of the requested cell (slot map + interlock)
#endif
    };
    struct pkt_t
    {
        wf_t lo, hi; // even column, odd column
        ep_t ep;
        bool last;
    };

    /** Decode one store word to PE_NUM 4-bit pointers (stock layout; relocated flags with TB_RELOC). */
    inline wf_t DecodeWF(const tb_word_t &w)
    {
#pragma HLS inline
        wf_t r = 0;
#if TB_SCHEME == 1
#if defined(ATBWIN_RAW3)
        r = (wf_t)w.range(3 * PE_NUM - 1, 0); // raw 3-bit codes, decoded after the ring read
#elif defined(TB_RELOC) && TB_RELOC
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            r.range(4 * p + 3, 4 * p) = TBMem::RelocBinCell((ap_uint<3>)w.range(3 * p + 2, 3 * p));
        }
#else
        r = (wf_t)w; // 4 b/cell, stock pointer
#endif
#else
#pragma HLS array_partition variable = TB_R3_DEC_ROM type = complete
        // one 10-bit ROM lookup per byte (5 trits), as tb_win.h
        for (int g = 0; g < TB_R3_GROUPS; g++)
        {
#pragma HLS unroll
            const ap_uint<10> t = TB_R3_DEC_ROM[(ap_uint<8>)w.range(8 * g + 7, 8 * g)];
            for (int k = 0; k < 5; k++)
            {
#pragma HLS unroll
                const int p = 5 * g + k;
                if (p < PE_NUM)
                {
                    const ap_uint<2> d = t.range(2 * k + 1, 2 * k);
#if defined(ATBWIN_RAW3)
                    r.range(3 * p + 1, 3 * p) = d;
                    r[3 * p + 2] = w[TB_RBIT_BASE + p];
#elif defined(TB_RELOC) && TB_RELOC
                    r.range(4 * p + 3, 4 * p) = TBMem::RelocR3Cell(d, (bool)w[TB_RBIT_BASE + p]);
#else
                    const ap_uint<2> fl = w.range(TB_FLAG_BASE + 2 * p + 1, TB_FLAG_BASE + 2 * p);
                    r.range(4 * p + 3, 4 * p) = (((ap_uint<4>)fl << 2) | (ap_uint<4>)(d + 1));
#endif
                }
            }
        }
#endif
        return r;
    }

    struct RdState
    {
        int a;
        ep_t ep;
        bool started;
    };

    /** One reader cycle. Returns false when a `done` request was taken (the caller then writes the last packet). */
    inline bool TbAReaderIter(TBM_PARAM(mem), hls::stream<req_t> &req, hls::stream<pkt_t> &words, RdState &s)
    {
#pragma HLS inline
        req_t n;
        if (req.read_nb(n))
        {
            if (n.done)
                return false;
            s.a = n.addr < 0 ? 0 : (n.addr > ATBWIN_NPAIRS - 1 ? ATBWIN_NPAIRS - 1 : n.addr);
            s.ep = n.ep;
            s.started = true;
        }
        if (s.started)
        {
            const int a0 = 2 * s.a;
            const int a1 = (TBMEM_SIZE % 2 == 0 || a0 + 1 < TBMEM_SIZE) ? a0 + 1 : a0;
            const tb_word_t d0 = TBM_READ(mem, a0);
            const tb_word_t d1 = TBM_READ(mem, a1);
            pkt_t p;
            p.lo = DecodeWF(d0);
            p.hi = DecodeWF(d1);
            p.ep = s.ep;
            p.last = false;
            words.write(p);
            s.a = s.a > 0 ? s.a - 1 : 0;
        }
        return true;
    }

    inline pkt_t LastPkt()
    {
#pragma HLS inline
        pkt_t p;
        p.lo = 0;
        p.hi = 0;
        p.ep = 0;
        p.last = true;
        return p;
    }


#ifdef FAST_ACHASE
    /*
     * [dphls_swg_chase] FAST_ACHASE (notes/swg_chase/NOTES.md): one process per block owns the split store (main URAM +
     * sidecar BRAM, both ram_s2p: one write and one read port) for the whole call; it replaces TbAReader. Per cycle:
     *  - write side (grants): the fill's strip j of batch k (parity par) goes to slot par ? CKM - j : j; the traceback
     *    of batch k - 1 (parity !par) reads its strip c in slot par ? c : CKM - c, so fill strip j and traceback strip
     *    c share a slot iff c = CKM - j. Grant j (gq, in order, CK_NUM per step) is given once the traceback is not
     *    active or its current request strip < CKM - j (both through an ACHASE_GD-cycle delay line); before the first
     *    request every slot is held (ck = CKM). The fill reads grant j before strip j, so every queued write is applied
     *    at once (no per-write check). The traceback's request strip never increases, so a released slot stays free.
     *  - read side: requests (pair address + strip, mapped to the physical slot), ONE word per cycle (the URAM's second
     *    port is the write port): word 2a+1 then 2a, one pair packet every two cycles, descending; credits instead of
     *    a blocking packet write (a word is read only if a packet slot is guaranteed; the decider returns one token
     *    per packet), so a slow decider never stalls the fill's writes.
     * The loop ends when the fill's `last` marker, every grant, the reader's `last` packet and every credit are in.
     * Words read across a strip boundary (pair straddling, descending past the slot) are garbage, never used: the
     * decider restarts (new request) at every strip crossing and never reads a cell of another strip from a pair.
     */
#ifndef ACHASE_GD
#ifdef GA_MERGED_STRIPS
// [dphls_ga_ms, from dphls_swg_ms] the read map (hb / roff compare + add in front of the store address) made TbOwnLoop 9 deep at 4 ns
// (v1 csynth, base 5); the grant delay line must stay longer than the owner pipeline (reads of a released slot still
// in flight), so 12 here.
#ifdef GA_MS_OREG
// [dphls_ga_ms2] GA_MS_OREG adds the decode / FIFO-write stage after the read: TbOwnLoop depth 12 at 3.333 ns (OOC ms_v3
// csynth; 11 at 4 ns PE256), so GD 14 keeps depth < GD with a margin of 2.
#define ACHASE_GD 14
#else
#define ACHASE_GD 12
#endif
#else
#define ACHASE_GD 8
#endif
#endif
// [dphls_ga_ms2] GA_MS_OREG (merged owner only): the store word is registered after the read (OwnState::dr) and decoded /
// written to the words FIFO in the next cycle, so the URAM bank mux and the r3 decode are no longer one path into the
// FIFO (OOC ms_v2 worst class: URAM CLK -> bank mux -> decode -> words DIN, 5 levels, -0.960 @2.6 ns). Each packet
// reaches the decider one cycle later; the read side (addresses, credits, slot map) is unchanged, so no new store hazard.
#if defined(GA_MS_OREG) && !defined(GA_MERGED_STRIPS)
#error "GA_MS_OREG needs GA_MERGED_STRIPS"
#endif
#ifdef GA_MERGED_STRIPS
#define ACH_PP_PARAM_O , int pp
#else
#define ACH_PP_PARAM_O
#endif
#define ACH_CRED TBWIN_DEPTH
    typedef ap_uint<6> ach_ck_t;
    typedef ap_int<18> ach_pa_t;

    struct OwnState
    {
        bool fill_done;
        ach_ck_t ck_cur;             // strip of the traceback's latest request
        bool act;                    // traceback of the previous batch still reading
        ap_uint<6 * ACHASE_GD> ck_d; // delay line of ck_cur (oldest in the top 6 bits)
        ap_uint<ACHASE_GD> act_d;    // delay line of act
        ach_pa_t pa;                 // physical word index of the current pair's even (lo) word (may be -1)
        ep_t ep;
        bool started;
        bool ph;                     // the pair's hi word has been read
        wf_t hi;
        bool stop;
        bool tb_done;
        ap_uint<8> cred;
        bool par;                    // parity of the batch being filled
        ap_uint<6> g;                // strips granted to the fill so far (in order)
#ifdef GA_MERGED_STRIPS
        ap_uint<13> pp;              // [dphls_ga_ms, from dphls_swg_ms] strip period P of the batch being traced back
        ach_pa_t hb;                 // physical word below which the requested strip's words are relocated (head)
        ach_pa_t roff;               // relocation offset of those words (0 for strip 0)
#endif
#ifdef GA_MS_OREG
        tb_word_t dr;                // [dphls_ga_ms2] GA_MS_OREG: store word read in the previous cycle (registered)
        bool bv;                     // dr holds a word to decode this cycle
        bool bhi;                    // it is a pair's hi word (else the lo word / the last packet)
        bool bl;                     // it is the last packet
#endif
#ifndef __SYNTHESIS__
        ach_w_t pw;                  // csim: held write (applied once its strip is granted)
        bool have_w;
#endif
    };

#ifdef GA_MERGED_STRIPS
    inline void OwnInit(OwnState &s, bool par, bool do_tb, int pp)
#else
    inline void OwnInit(OwnState &s, bool par, bool do_tb)
#endif
    {
#pragma HLS inline
#ifdef GA_MERGED_STRIPS
        s.pp = (ap_uint<13>)pp;
        s.hb = 0;
        s.roff = 0;
#endif
        s.fill_done = false;
        s.ck_cur = ACH_CKM;
        s.act = do_tb;
        for (int i = 0; i < ACHASE_GD; i++)
        {
#pragma HLS unroll
            s.ck_d.range(6 * i + 5, 6 * i) = ACH_CKM;
            s.act_d[i] = do_tb;
        }
        s.pa = 0;
        s.ep = 0;
        s.started = false;
        s.ph = false;
        s.hi = 0;
        s.stop = false;
        s.tb_done = false;
        s.cred = ACH_CRED;
        s.par = par;
        s.g = 0;
#ifdef GA_MS_OREG
        s.dr = 0;
        s.bv = false;
        s.bhi = false;
        s.bl = false;
#endif
#ifndef __SYNTHESIS__
        s.pw.addr = 0;
        s.pw.ck = 0;
        s.pw.last = false;
        s.pw.w = 0;
        s.have_w = false;
#endif
    }

    inline bool OwnFinished(const OwnState &s)
    {
#pragma HLS inline
#ifdef GA_MS_OREG
        return s.fill_done && s.tb_done && s.cred == ACH_CRED && s.g == CK_NUM && !s.bv;
#else
        return s.fill_done && s.tb_done && s.cred == ACH_CRED && s.g == CK_NUM;
#endif
    }

    /** Write side: grant the next strip if its slot is free; apply the queued fill writes. */
    inline void OwnWrite(TBM_PARAM(mem), ach_wq_t &wq, hls::stream<ap_uint<1>> &gq, OwnState &s)
    {
#pragma HLS inline
        const ach_ck_t ck_g = s.ck_d.range(6 * ACHASE_GD - 1, 6 * (ACHASE_GD - 1));
#ifdef ACHASE_MUT_CK
        // mutation test only: off by one -- the slot of the strip the traceback is reading is released too
        bool gblk = s.act_d[ACHASE_GD - 1] && (ach_ck_t)(ACH_CKM - (ach_ck_t)s.g) < ck_g;
#else
        bool gblk = s.act_d[ACHASE_GD - 1] && (ach_ck_t)(ACH_CKM - (ach_ck_t)s.g) <= ck_g;
#endif
#ifdef ACHASE_MUT
        gblk = false; // mutation test only: no interlock (grant every strip at once)
#endif
#ifdef __SYNTHESIS__
        if (s.g != CK_NUM && !gblk && gq.write_nb(1))
            s.g = s.g + 1;
        ach_w_t c;
        if (!s.fill_done && wq.read_nb(c))
        {
            if (c.last)
                s.fill_done = true;
            else
                TBM_WRITE(mem, (int)c.addr, c.w);
        }
#else
        (void)gq;
        const bool wr = s.have_w && !s.pw.last && s.pw.ck < s.g;
        const bool fin = s.have_w && s.pw.last && s.g == CK_NUM;
        if (s.g != CK_NUM && !gblk)
            s.g = s.g + 1;
        if (wr)
            TBM_WRITE(mem, (int)s.pw.addr, s.pw.w);
        if (fin)
        {
            s.fill_done = true;
            s.have_w = false;
        }
        else if (!s.fill_done && (!s.have_w || wr))
            s.have_w = wq.read_nb(s.pw);
#endif
    }

    /** Read side: requests, credits, one store word per cycle (pair packet every two); the delay lines. */
    inline void OwnRead(TBM_PARAM(mem), hls::stream<req_t> &req, hls::stream<pkt_t> &words,
                        hls::stream<ap_uint<1>> &ret, OwnState &s)
    {
#pragma HLS inline
        ap_uint<1> tk;
        const bool got = ret.read_nb(tk);
#ifdef GA_MS_OREG
        // [dphls_ga_ms2] GA_MS_OREG, second stage: decode the word read in the previous cycle (from the register dr, not
        // from the store's read data) and assemble / write its packet. The packet's credit was taken when it was read.
        if (s.bv)
        {
            const wf_t dwr = DecodeWF(s.dr);
            if (s.bhi)
                s.hi = dwr;
            else
            {
                pkt_t p;
                p.lo = dwr;
                p.hi = s.hi;
                p.ep = s.ep;  // still the word's request: a new request is read only below, after this stage
                p.last = s.bl;
                words.write(p);
            }
            s.bv = false;
        }
#endif
        req_t n;
        if (!s.stop && req.read_nb(n))
        {
            if (n.done)
            {
                s.stop = true;
                s.act = false;
            }
            else
            {
                const int a = n.addr < 0 ? 0 : (n.addr > ATBWIN_NPAIRS - 1 ? ATBWIN_NPAIRS - 1 : n.addr);
                // traceback batch parity !par: logical strip c lives in slot par ? c : CKM - c
#ifdef ACHASE_MUT_MAP
                const int dl = !s.par ? 0 : ((int)ACH_CKM - 2 * (int)n.ck) * ACH_WPS; // mutation: parity flipped
#else
                const int dl = s.par ? 0 : ((int)ACH_CKM - 2 * (int)n.ck) * ACH_WPS;
#endif
                s.pa = (ach_pa_t)(2 * a + dl);
#ifdef GA_MERGED_STRIPS
                // [dphls_ga_ms, from dphls_swg_ms] merged-strip layout: wavefronts w < PE - 1 of strip c >= 1 live in slot(c - 1) at
                // offset P + w (the slot below for the plain batch layout, the slot above for the reversed one)
                {
                    const int nb = s.par ? (int)n.ck * ACH_WPS : ((int)ACH_CKM - (int)n.ck) * ACH_WPS;
                    s.hb = (ach_pa_t)(nb + PE_NUM - 1);
#ifdef GA_MS_MUT_OWN
                    s.roff = 0;  // mutation test only: the owner does not relocate
#else
                    s.roff = (n.ck == 0) ? (ach_pa_t)0 : (ach_pa_t)(s.par ? (int)s.pp - ACH_WPS : (int)s.pp + ACH_WPS);
#endif
                }
#endif
                s.ep = n.ep;
                s.started = true;
                s.ph = false;
                s.ck_cur = n.ck;
            }
        }
        const bool do_last = s.stop && !s.tb_done;
        const bool do_rd = !s.stop && s.started;
        bool push = false;
        if (s.cred != 0 && (do_last || do_rd))
        {
#ifdef GA_MERGED_STRIPS
            const ach_pa_t xhi = s.pa + 1, xlo = s.pa;
            const ach_pa_t phi = xhi < s.hb ? (ach_pa_t)(xhi + s.roff) : xhi;
            const ach_pa_t plo = xlo < s.hb ? (ach_pa_t)(xlo + s.roff) : xlo;
            const int ihi = phi > (ach_pa_t)(TBMEM_SIZE - 1) ? (int)(TBMEM_SIZE - 1) : (phi < 0 ? 0 : (int)phi);
            const int ilo = plo > (ach_pa_t)(TBMEM_SIZE - 1) ? (int)(TBMEM_SIZE - 1) : (plo < 0 ? 0 : (int)plo);
#else
            const ach_pa_t phi = s.pa + 1;
            const int ihi = phi > (ach_pa_t)(TBMEM_SIZE - 1) ? (int)(TBMEM_SIZE - 1) : (int)phi;
            const int ilo = s.pa < 0 ? 0 : (int)s.pa;
#endif
            // unconditional read (data unused for the last packet)
            const tb_word_t d = TBM_READ(mem, s.ph ? ilo : ihi);
#ifdef GA_MS_OREG
            // first stage: register the raw word; it is decoded and written in the next cycle (above)
            s.dr = d;
            s.bv = true;
            s.bhi = !s.ph && !do_last;
            s.bl = do_last;
            if (!s.ph && !do_last)
                s.ph = true;
            else
            {
                push = true;
#else
            const wf_t dw = DecodeWF(d);
            if (!s.ph && !do_last)
            {
                s.hi = dw;
                s.ph = true;
            }
            else
            {
                pkt_t p;
                p.lo = dw;
                p.hi = s.hi;
                p.ep = s.ep;
                p.last = do_last;
                words.write(p);
                push = true;
#endif
                if (do_last)
                    s.tb_done = true;
                else
                {
                    s.pa = s.pa > 0 ? (ach_pa_t)(s.pa - 2) : s.pa; // down to the pair holding physical word 0 (lo may be -1)
                    s.ph = false;
                }
            }
        }
        s.cred = s.cred + (got ? 1 : 0) - (push ? 1 : 0);
        s.ck_d = (s.ck_d << 6) | (ap_uint<6 * ACHASE_GD>)s.ck_cur;
        s.act_d = (s.act_d << 1) | (ap_uint<ACHASE_GD>)(s.act ? 1 : 0);
    }

    /** The store owner process (one per block). */
    static void TbAOwner(TBM_PARAM(mem), ach_wq_t &wq, hls::stream<ap_uint<1>> &gq, hls::stream<req_t> &req,
                         hls::stream<pkt_t> &words, hls::stream<ap_uint<1>> &ret, bool par, bool do_tb ACH_PP_PARAM_O)
    {
#pragma HLS inline off
        OwnState s;
#ifdef GA_MERGED_STRIPS
        OwnInit(s, par, do_tb, pp);
#else
        OwnInit(s, par, do_tb);
#endif
    TbOwnLoop:
        while (!OwnFinished(s))
        {
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = mem type = inter false
#pragma HLS dependence variable = mem type = intra false
#ifdef TB_XBITS
#pragma HLS dependence variable = mem_x type = inter false
#pragma HLS dependence variable = mem_x type = intra false
#endif
            OwnWrite(TBM_ARG(mem), wq, gq, s);
            OwnRead(TBM_ARG(mem), req, words, ret, s);
        }
    }

#ifndef __SYNTHESIS__
    // csim stand-in for the owner: the same OwnWrite / OwnRead bodies, pumped by the decider. The whole fill has already
    // run (dataflow is sequential in csim), so every fill write is queued: the most aggressive writer possible, held
    // back only by the grants. ACHASE_STRESS: 0..3 write attempts per owner cycle (random); ACHASE_STRESS=N (N > 1): 0..N.
    struct AchCsim
    {
        tbm_main_t *mem;
#ifdef TB_XBITS
        tb_xmem_t *mem_x;
#define ACH_CSIM_MEM *g_csim_own.mem, *g_csim_own.mem_x
#else
#define ACH_CSIM_MEM *g_csim_own.mem
#endif
        ach_wq_t *wq;
        hls::stream<ap_uint<1>> *gq;
        hls::stream<req_t> *req;
        hls::stream<ap_uint<1>> *ret;
        OwnState s;
    };
    extern AchCsim g_csim_own;
    inline void AchPump(hls::stream<pkt_t> &words)
    {
#ifdef ACHASE_STRESS
        static unsigned lcg = 777u;
        lcg = lcg * 1103515245u + 12345u;
#if ACHASE_STRESS > 1
        const int nw = (lcg >> 16) % (ACHASE_STRESS + 1); // ACHASE_STRESS=N: 0..N write attempts per owner cycle
#else
        const int nw = (lcg >> 16) % 4;
#endif
        for (int i = 0; i < nw; i++)
            OwnWrite(ACH_CSIM_MEM, *g_csim_own.wq, *g_csim_own.gq, g_csim_own.s);
#else
        OwnWrite(ACH_CSIM_MEM, *g_csim_own.wq, *g_csim_own.gq, g_csim_own.s);
#endif
        OwnRead(ACH_CSIM_MEM, *g_csim_own.req, words, *g_csim_own.ret, g_csim_own.s);
    }
#endif
    /** Decider side: return one credit per packet read. */
#define ACH_RET(ret) (ret).write_nb(1) // never full: at most ACH_CRED tokens outstanding = its depth
#endif // FAST_ACHASE

#ifndef __SYNTHESIS__
    struct CsimReader
    {
        tbm_main_t *mem;
#ifdef TB_XBITS
        tb_xmem_t *mem_x;
#endif
        hls::stream<req_t> *req;
        RdState s;
        bool finished;
    };
    extern CsimReader g_csim_ard;
    inline void CsimPump(hls::stream<pkt_t> &words)
    {
        if (g_csim_ard.finished || words.size() >= TBWIN_DEPTH + 3)
            return;
#ifdef TB_XBITS
        if (!TbAReaderIter(*g_csim_ard.mem, *g_csim_ard.mem_x, *g_csim_ard.req, words, g_csim_ard.s))
#else
        if (!TbAReaderIter(*g_csim_ard.mem, *g_csim_ard.req, words, g_csim_ard.s))
#endif
        {
            words.write(LastPkt());
            g_csim_ard.finished = true;
        }
    }
#ifdef FAST_ACHASE
#define CsimPump(w) AchPump(w)
#endif
#ifdef TBWIN_JITTER
    inline void CsimPumpJitter(hls::stream<pkt_t> &words)
    {
        static unsigned lcg = 12345u;
        lcg = lcg * 1103515245u + 12345u;
        const int n = (lcg >> 16) % 3;
        for (int i = 0; i < n; i++)
            CsimPump(words);
    }
#define ATBWIN_PUMP(w) CsimPumpJitter(w)
#else
#define ATBWIN_PUMP(w) CsimPump(w)
#endif
#define ATBWIN_PUMP_UNTIL_NONEMPTY(w)                         \
    do                                                        \
    {                                                         \
        int guard_ = 0;                                       \
        while ((w).empty() && guard_++ < 100000)              \
            CsimPump(w);                                      \
        if ((w).empty())                                      \
        {                                                     \
            fprintf(stderr, "ATBWIN csim: reader starved\n"); \
            exit(5);                                          \
        }                                                     \
    } while (0)
#else
#define ATBWIN_PUMP(w)
#define ATBWIN_PUMP_UNTIL_NONEMPTY(w)
#endif

    static void TbAReader(TBM_PARAM(mem), hls::stream<req_t> &req, hls::stream<pkt_t> &words)
    {
#pragma HLS inline off
        RdState s;
        s.a = 0;
        s.ep = 0;
        s.started = false;
    TbReadLoop:
        while (true)
        {
#pragma HLS pipeline II = 1
            if (!TbAReaderIter(TBM_ARG(mem), req, words, s))
                break;
        }
        words.write(LastPkt());
    }

    static void TbADecider(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                           int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len)
    {
#pragma HLS inline off
        rent_t ring[8][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

        int pe = pe_idx;
        int col = col_idx;
        int v_row = v_row_in;
        int v_col = v_col_in;

        int w_id = 0;
        tbr_t navigation = AL_MMI; // carried across iterations (StateMapping may leave it unchanged), as the original
        TB_STATE state = (TB_STATE)0;
        tbp_t ptr = 0;
        ep_t ep = 0;
        bool first = true;
        bool end = false;
        int guard = 0; // watchdog: total step-loop iterations

    TbSegLoop:
        while (!end)
        {
#pragma HLS loop_tripcount min = 17 max = 17
            // (re)start the stream at the pair holding the current cell
            const int a0 = col >> 1;
            req_t r;
            r.addr = a0;
            r.ep = ep;
            r.done = false;
            req.write(r);
            pkt_t x;
        TbDrain:
            do
            {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = 1 max = 12
                ATBWIN_PUMP_UNTIL_NONEMPTY(words);
                x = words.read();
#ifdef ATBWIN_MUT_EPOCH
            } while (x.last);
#else
            } while (x.ep != ep || x.last);
#endif
            for (int p = 0; p < PE_NUM; p++)
            {
#pragma HLS unroll
                ring[(2 * a0) & 7][p] = (rent_t)x.lo.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                ring[(2 * a0 + 1) & 7][p] = (rent_t)x.hi.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
            }
            const wf_t cur = (col & 1) ? x.hi : x.lo;
#ifdef ATBWIN_MUT_RELOAD
            if (first)
#endif
                ptr = DecEnt((rent_t)cur.range(ATB_EB * pe + ATB_EB - 1, ATB_EB * pe));
            if (first)
            {
                ALIGN_TYPE::Traceback::StateInit(ptr, state);
                first = false;
            }
            int F = a0 - 1; // next pair to insert; pairs F+1 .. a0 are in the ring

        TracebackLoop:
            while (true)
            {
#pragma HLS pipeline II = 1
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP / 16 max = FAST_TB_TRIP / 16
#endif
                ATBWIN_PUMP(words);
                const int A = col >> 1;
                // candidates of the next cell, from the registered position (independent of this step's pointer)
                const ap_uint<3> s1 = (ap_uint<3>)(col - 1);
                const ap_uint<3> s2 = (ap_uint<3>)(col - 2);
                const int pm1 = (pe == 0) ? PE_NUM - 1 : pe - 1;
                const tbp_t c_left = DecEnt(ring[s1][pe]);
                const tbp_t c_up = DecEnt(ring[s1][pm1]);
                const tbp_t c_diag = DecEnt(ring[s2][pm1]);
#ifdef ATBWIN_MUT_READY
                const bool ready = true;
#else
                const bool ready = (F <= A - 2); // pairs A and A-1 present
#endif
                bool leave = false;
                if (ready)
                {
                    ALIGN_TYPE::Traceback::StateMapping(ptr, state, navigation);
                    if (w_id < ATBWIN_TBMAX)
                        traceback_out[w_id] = navigation;
                    w_id++;
                    if (v_row <= 0 || v_col <= 0)
                    {
                        end = true;
                        leave = true;
                    }
#ifndef ATBWIN_MUT_NULL0
                    else if (navigation == AL_NULL)
                    {
                        // state switch: same cell, same pointer
                    }
#endif
                    else if (navigation == AL_INS)
                    {
                        col--;
                        v_col--;
                        ptr = c_left;
                    }
#ifdef ATBWIN_MUT_NULL0
                    else if (navigation != AL_DEL && navigation != AL_MMI && navigation != AL_NULL)
#else
                    else if (navigation != AL_DEL && navigation != AL_MMI)
#endif
                    {
                        // AL_END (or any non-move code): NextAddressFixedSize's stop
                        end = true;
                        leave = true;
                    }
                    else if (pe == 0)
                    {
                        // up / diag from PE 0: previous strip (NextAddressFixedSize<MAX_REFERENCE_LENGTH>), restart
                        col = col - MAX_REFERENCE_LENGTH - (navigation == AL_MMI ? 1 : 0);
                        pe = PE_NUM - 1;
                        v_row--;
                        if (navigation == AL_MMI)
                            v_col--;
                        leave = true;
                    }
#ifdef ATBWIN_MUT_NULL0
                    else if (navigation == AL_NULL)
                    {
                    }
#endif
                    else if (navigation == AL_DEL)
                    {
                        col--;
                        pe--;
                        v_row--;
                        ptr = c_up;
                    }
                    else
                    {
                        col -= 2;
                        pe--;
                        v_row--;
                        v_col--;
                        ptr = c_diag;
                    }
                }
                // insert the next streamed pair unless that would overwrite pair A (decided on the registered A)
                if (F >= A - 3)
                {
                    ATBWIN_PUMP_UNTIL_NONEMPTY(words);
                    const pkt_t y = words.read();
                    const ap_uint<2> sl = (ap_uint<2>)F;
                    for (int p = 0; p < PE_NUM; p++)
                    {
#pragma HLS unroll
                        ring[2 * sl][p] = (rent_t)y.lo.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                        ring[2 * sl + 1][p] = (rent_t)y.hi.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                    }
                    F--;
                }
                if (++guard > 8 * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH))
                {
                    end = true; // watchdog: should never fire; tb_len = 0 flags it
                    w_id = -1;
                    leave = true;
                }
                if (leave)
                    break;
            }
            ep++;
        }

        // stop the reader and drain until its last packet
        req_t d;
        d.addr = 0;
        d.ep = 0;
        d.done = true;
        req.write(d);
        pkt_t z;
    TbFinal:
        do
        {
#pragma HLS pipeline II = 1
            ATBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = words.read();
        } while (!z.last);

        if (w_id < 0)
        {
            tb_len = 0;
            return;
        }
        if (w_id < ATBWIN_TBMAX)
            traceback_out[w_id] = AL_END;
        tb_len = w_id + 1; // entries written, including the AL_END terminator (as TracebackFixedSize)
    }

#ifdef ATBWIN_FLAT
#ifdef ATBWIN_FLAT2
    /** [dphls_swg_lean2] ATBWIN_FLAT2 (needs ATBWIN_FLAT): TbADeciderFlat with the ring insert registered and the loop
     *  state narrowed (notes/swg_lean2/NOTES.md). The chip limiter of dphls_swg_lean was col_reg -> (A - 3 >= F compare,
     *  32-bit, 4 CARRY8) -> read_nb -> take -> 1,024 ring-register CEs (4.74 ns, 81 % route).
     *   - Registered insert: a taken packet goes to a pending register (pv, one-hot slot poh, plo/phi loaded every iteration) and is written into the ring in
     *     the NEXT iteration, after that iteration's candidate reads; the ring CEs come from the poh register only.
     *   - D = A - F (pairs F+1 .. A issued to the ring, F = next pair to insert) replaces the wide F / A compares:
     *     do_rd: F >= A - 3  <=>  D <= 3;  ready (pair A-1 committed): F_committed <= A - 2 with F_committed = F + pv
     *     <=>  D - pv >= 2.  D in [1, 4]; F's low 2 bits (slot) kept in F2. A step lowers A by dA (MMI 1; INS / DEL 1 iff
     *     col even), so D' = D - dA + (STEP take).
     *   - The restart pair (DRAIN take) is pending in the iteration after the take; the reload reads it through the ring,
     *     so the reload waits one iteration while that write is pending (pdr): +1 cycle per strip crossing.
     *   - col / pe / v_row / v_col / w_id / guard in narrow ap_int (values unchanged); the epoch compare uses ep as of the
     *     iteration start.
     *  Branch order, StateMapping, the mutation hooks and the output are TbADeciderFlat's. */
    static constexpr int AtbClog2(long v) { return v <= 1 ? 0 : 1 + AtbClog2((v + 1) / 2); }
#ifdef FAST_ACHASE
    // [dphls_swg_chase] + ck_idx (the start strip; every request carries the current strip), credit return (one token
    // per packet read), do_tb = false: no traceback (done request + the last packet only, tb_len = 0).
    static void TbADeciderFlat(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                               int ck_idx, int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len,
                               hls::stream<ap_uint<1>> &ret, bool do_tb)
#else
    static void TbADeciderFlat(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                               int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len)
#endif
    {
#pragma HLS inline off
        typedef ap_int<AtbClog2((long)TBMEM_SIZE + 1) + 2> col_t;
        typedef ap_int<AtbClog2((long)(MAX_QUERY_LENGTH > MAX_REFERENCE_LENGTH ? MAX_QUERY_LENGTH : MAX_REFERENCE_LENGTH) + 1) + 2> vrc_t;
        typedef ap_int<AtbClog2(8L * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) + 2) + 2> wid_t; // >= the guard bound
        typedef ap_uint<AtbClog2((long)PE_NUM)> pe_t;
        typedef ap_uint<AtbClog2(8L * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) + 2) + 1> grd_t;
        rent_t ring[8][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

        pe_t pe = pe_idx;
        col_t col = col_idx;
        vrc_t v_row = v_row_in;
        vrc_t v_col = v_col_in;

        wid_t w_id = 0;
        tbr_t navigation = AL_MMI;
        TB_STATE state = (TB_STATE)0;
        tbp_t ptr = 0;
        ep_t ep = 0;
        bool first = true;
#ifdef FAST_ACHASE
        bool end = !do_tb;
        ap_uint<6> tck = ck_idx; // strip of the current cell
#else
        bool end = false;
#endif
        bool reload = false;
        ap_uint<2> mode = 0; // 0 REQ, 1 DRAIN, 2 STEP
        ap_uint<3> D = 1;    // A - F
        ap_uint<2> F2 = 0;   // F & 3
        bool pv = false, pdr = false; // pending insert valid / it is the restart pair
        ap_uint<4> poh = 0;           // pending insert: one-hot pair slot (0 = none)
        wf_t plo = 0, phi = 0;
        grd_t guard = 0;
        bool gfail = false;
#ifdef ATBWIN_OUTREG
        // [ATBWIN_OUTREG] path-output write registered: the step stores (code, index, valid) and the NEXT iteration
        // (or the drain after the loop) writes traceback_out, so its write enable is a register (the lean2 bin chip's
        // limiter: words FIFO data -> take -> ready -> tb_streams_b WE). Values written are unchanged.
        bool ov = false;
        wid_t ow = 0;
        tbr_t onav = AL_END;
#endif

    TbFlatLoop:
        while (!end)
        {
#pragma HLS pipeline II = 1
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP max = FAST_TB_TRIP
#endif
            ATBWIN_PUMP(words);
#ifdef ATBWIN_OUTREG
            if (ov)
                traceback_out[(int)ow] = onav;
            bool ov_n = false;
#endif
            const col_t A = col >> 1;
            const ap_uint<3> s1 = reload ? (ap_uint<3>)col.range(2, 0) : (ap_uint<3>)(col - 1).range(2, 0);
            const ap_uint<3> s2 = (ap_uint<3>)(col - 2).range(2, 0);
            const pe_t pm1 = (pe == 0) ? (pe_t)(PE_NUM - 1) : (pe_t)(pe - 1);
            const tbp_t c_left = DecEnt(ring[s1][pe]);
            const tbp_t c_up = DecEnt(ring[s1][pm1]);
            const tbp_t c_diag = DecEnt(ring[s2][pm1]);
            const bool in_step = (mode == 2);
            const bool do_rd = (mode == 1) || (in_step && D <= 3); // registered D
            const ep_t ep0 = ep; // epoch as of the iteration start (ep changes only in STEP, where every packet is taken)
            const ap_uint<2> wsl = (mode == 1) ? (ap_uint<2>)A.range(1, 0) : F2;
            ap_uint<1> dA = 0;
            if (mode == 0)
            {
                req_t r;
                r.addr = (int)A;
                r.ep = ep;
                r.done = false;
#ifdef FAST_ACHASE
                r.ck = tck;
#endif
                req.write(r);
                mode = 1;
            }
            else if (in_step)
            {
                if (reload)
                {
                    if (!(pv && pdr)) // restart pair committed
                    {
#ifdef ATBWIN_MUT_RELOAD
                        if (first)
#endif
                            ptr = c_left; // ring[col & 7][pe]: the restart cell
                        if (first)
                        {
                            ALIGN_TYPE::Traceback::StateInit(ptr, state);
                            first = false;
                        }
                        reload = false;
                    }
                }
                else
                {
#ifdef ATBWIN_MUT_READY
                    const bool ready = true;
#else
                    const bool ready = pv ? (D >= 3) : (D >= 2);
#endif
                    if (ready)
                    {
                        ALIGN_TYPE::Traceback::StateMapping(ptr, state, navigation);
#ifdef ATBWIN_OUTREG
                        ov_n = (w_id < ATBWIN_TBMAX);
                        ow = w_id;
                        onav = navigation;
#else
                        if (w_id < ATBWIN_TBMAX)
                            traceback_out[(int)w_id] = navigation;
#endif
                        w_id++;
                        if (v_row <= 0 || v_col <= 0)
                        {
                            end = true;
                        }
#ifndef ATBWIN_MUT_NULL0
                        else if (navigation == AL_NULL)
                        {
                        }
#endif
                        else if (navigation == AL_INS)
                        {
                            dA = !col[0];
                            col--;
                            v_col--;
                            ptr = c_left;
                        }
#ifdef ATBWIN_MUT_NULL0
                        else if (navigation != AL_DEL && navigation != AL_MMI && navigation != AL_NULL)
#else
                        else if (navigation != AL_DEL && navigation != AL_MMI)
#endif
                        {
                            end = true;
                        }
                        else if (pe == 0)
                        {
                            col = col - MAX_REFERENCE_LENGTH - (navigation == AL_MMI ? 1 : 0);
                            pe = (pe_t)(PE_NUM - 1);
                            v_row--;
                            if (navigation == AL_MMI)
                                v_col--;
                            mode = 0; // restart: request in the next iteration with the new epoch
                            ep++;
#ifdef FAST_ACHASE
                            tck--;
#endif
                        }
#ifdef ATBWIN_MUT_NULL0
                        else if (navigation == AL_NULL)
                        {
                        }
#endif
                        else if (navigation == AL_DEL)
                        {
                            dA = !col[0];
                            col--;
                            pe--;
                            v_row--;
                            ptr = c_up;
                        }
                        else
                        {
                            dA = 1;
                            col -= 2;
                            pe--;
                            v_row--;
                            v_col--;
                            ptr = c_diag;
                        }
                    }
                }
            }
            // commit last iteration's insert (after this iteration's ring reads: the reads see the ring as of the
            // iteration start, so the CEs are driven by the poh register)
            for (int q = 0; q < 4; q++)
            {
#pragma HLS unroll
                if (poh[q]) // CE straight from a register
                {
                    for (int p = 0; p < PE_NUM; p++)
                    {
#pragma HLS unroll
                        ring[2 * q][p] = (rent_t)plo.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                        ring[2 * q + 1][p] = (rent_t)phi.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                    }
                }
            }
            // Non-blocking packet read (see TbADeciderFlat): a missing packet only delays.
            pkt_t y;
#ifndef __SYNTHESIS__
            y.lo = 0;
            y.hi = 0;
            y.ep = 0;
            y.last = false;
#endif
            bool got = false;
            if (do_rd)
                got = words.read_nb(y);
#ifdef FAST_ACHASE
            if (got)
                ACH_RET(ret);
#endif
            bool tk = false;
            if (got)
            {
#ifdef ATBWIN_MUT_EPOCH
                tk = in_step || !y.last;
#else
                tk = in_step || (y.ep == ep0 && !y.last);
#endif
            }
            pv = tk;
            pdr = tk && !in_step;
            poh = tk ? (ap_uint<4>)(1u << wsl) : (ap_uint<4>)0;
            plo = y.lo; // loaded every iteration (no CE from the FIFO flags); used only when poh != 0
            phi = y.hi;
            if (tk && !in_step)
            {
                D = 1; // F = A - 1: pairs F+1 .. A
                F2 = (ap_uint<2>)(A.range(1, 0) - 1);
                mode = 2;
                reload = true;
            }
            else
            {
                D = D - dA + (tk ? 1 : 0);
                if (tk)
                    F2--;
            }
#ifdef ATBWIN_OUTREG
            ov = ov_n;
#endif
            if (++guard > (grd_t)(8 * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH)))
            {
                end = true;
                gfail = true;
            }
        }
#ifdef ATBWIN_OUTREG
        if (ov)
            traceback_out[(int)ow] = onav; // the last step's code
#endif
#if defined(FAST_ACHASE) && defined(CLK_FINEARLY)
        // [dphls_swg_clk] CLK_FINEARLY: the terminator and tb_len are written BEFORE the done request / drain, so no
        // output write enable waits on the drain loop's exit (the chip's co-worst class: words BRAM FIFO dout (last)
        // -> TbFinal exit -> tb_streams_b WE / tb_len_b CE, -0.930 ns). Same values: nothing below changes w_id,
        // gfail or do_tb; the drain only empties the words FIFO and returns credits.
        if (!do_tb || gfail)
            tb_len = 0;
        else
        {
            if (w_id < ATBWIN_TBMAX)
                traceback_out[(int)w_id] = AL_END;
#ifdef CLK_FINEARLY_MUT
            tb_len = (idx_t)w_id;  // mutation test only: terminator not counted
#else
            tb_len = (idx_t)(w_id + 1);
#endif
        }
#endif

        req_t d;
        d.addr = 0;
        d.ep = 0;
        d.done = true;
#ifdef FAST_ACHASE
        d.ck = 0;
#endif
        req.write(d);
        pkt_t z;
    TbFinal:
        do
        {
#pragma HLS pipeline II = 1
            ATBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = words.read();
#ifdef FAST_ACHASE
            ACH_RET(ret);
#endif
        } while (!z.last);
#if defined(FAST_ACHASE) && defined(CLK_FINEARLY)
        return;
#endif
#ifdef FAST_ACHASE
        if (!do_tb)
        {
            tb_len = 0;
            return;
        }
#endif

        if (gfail)
        {
            tb_len = 0;
            return;
        }
        if (w_id < ATBWIN_TBMAX)
            traceback_out[(int)w_id] = AL_END;
        tb_len = (idx_t)(w_id + 1);
    }
#else
    /** [dphls_swg_lean] ATBWIN_FLAT: TbADecider as ONE pipelined loop (modes REQ / DRAIN / STEP) so the ring has a
     *  single writer: one packet read site (DRAIN: the restart pair, epoch-filtered; STEP: the next older pair when
     *  F >= A - 3) and one slot-pair write (slot = A in DRAIN, F in STEP). The pointer after a restart is reloaded
     *  through the ring's left-candidate read (index col instead of col - 1) in the first STEP iteration, which is
     *  the original's first TracebackLoop iteration (never ready: F = A - 1), so the step timing is unchanged; the
     *  REQ iteration replaces the outer-loop request write. Step logic, branch order, insert rule and the mutation
     *  hooks are TbADecider's. */
    static void TbADeciderFlat(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                               int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len)
    {
#pragma HLS inline off
        rent_t ring[8][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

        int pe = pe_idx;
        int col = col_idx;
        int v_row = v_row_in;
        int v_col = v_col_in;

        int w_id = 0;
        tbr_t navigation = AL_MMI;
        TB_STATE state = (TB_STATE)0;
        tbp_t ptr = 0;
        ep_t ep = 0;
        bool first = true;
        bool end = false;
        bool reload = false;
        ap_uint<2> mode = 0; // 0 REQ, 1 DRAIN, 2 STEP
        int F = 0;
        int guard = 0;

    TbFlatLoop:
        while (!end)
        {
#pragma HLS pipeline II = 1
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP max = FAST_TB_TRIP
#endif
            ATBWIN_PUMP(words);
            const int A = col >> 1;
            const ap_uint<3> s1 = reload ? (ap_uint<3>)col : (ap_uint<3>)(col - 1);
            const ap_uint<3> s2 = (ap_uint<3>)(col - 2);
            const int pm1 = (pe == 0) ? PE_NUM - 1 : pe - 1;
            const tbp_t c_left = DecEnt(ring[s1][pe]);
            const tbp_t c_up = DecEnt(ring[s1][pm1]);
            const tbp_t c_diag = DecEnt(ring[s2][pm1]);
            const bool in_step = (mode == 2);
            const bool do_rd = (mode == 1) || (in_step && F >= A - 3); // decided on the registered A / F
            const ap_uint<2> wsl = (mode == 1) ? (ap_uint<2>)A : (ap_uint<2>)F;
            if (mode == 0)
            {
                req_t r;
                r.addr = A;
                r.ep = ep;
                r.done = false;
                req.write(r);
                mode = 1;
            }
            else if (in_step)
            {
                if (reload)
                {
#ifdef ATBWIN_MUT_RELOAD
                    if (first)
#endif
                        ptr = c_left; // ring[col & 7][pe]: the restart cell
                    if (first)
                    {
                        ALIGN_TYPE::Traceback::StateInit(ptr, state);
                        first = false;
                    }
                    reload = false;
                }
                else
                {
#ifdef ATBWIN_MUT_READY
                    const bool ready = true;
#else
                    const bool ready = (F <= A - 2);
#endif
                    if (ready)
                    {
                        ALIGN_TYPE::Traceback::StateMapping(ptr, state, navigation);
                        if (w_id < ATBWIN_TBMAX)
                            traceback_out[w_id] = navigation;
                        w_id++;
                        if (v_row <= 0 || v_col <= 0)
                        {
                            end = true;
                        }
#ifndef ATBWIN_MUT_NULL0
                        else if (navigation == AL_NULL)
                        {
                        }
#endif
                        else if (navigation == AL_INS)
                        {
                            col--;
                            v_col--;
                            ptr = c_left;
                        }
#ifdef ATBWIN_MUT_NULL0
                        else if (navigation != AL_DEL && navigation != AL_MMI && navigation != AL_NULL)
#else
                        else if (navigation != AL_DEL && navigation != AL_MMI)
#endif
                        {
                            end = true;
                        }
                        else if (pe == 0)
                        {
                            col = col - MAX_REFERENCE_LENGTH - (navigation == AL_MMI ? 1 : 0);
                            pe = PE_NUM - 1;
                            v_row--;
                            if (navigation == AL_MMI)
                                v_col--;
                            mode = 0; // restart: request in the next iteration with the new epoch
                            ep++;
                        }
#ifdef ATBWIN_MUT_NULL0
                        else if (navigation == AL_NULL)
                        {
                        }
#endif
                        else if (navigation == AL_DEL)
                        {
                            col--;
                            pe--;
                            v_row--;
                            ptr = c_up;
                        }
                        else
                        {
                            col -= 2;
                            pe--;
                            v_row--;
                            v_col--;
                            ptr = c_diag;
                        }
                    }
                }
            }
            // Non-blocking packet read: a blocking read here would stall the whole pipeline, including the previous
            // (REQ) iteration's request write still in a later stage -> the reader never gets the request (deadlock in
            // RTL; csim is sequential and cannot show it). A missing packet only delays: DRAIN retries, and in STEP the
            // ring-ready check (F <= A - 2) holds the step until the insert happened.
            pkt_t y;
            bool got = false;
            if (do_rd)
                got = words.read_nb(y);
            if (got)
            {
#ifdef ATBWIN_MUT_EPOCH
                const bool take = in_step || !y.last;
#else
                const bool take = in_step || (y.ep == ep && !y.last);
#endif
                if (take)
                {
                    for (int p = 0; p < PE_NUM; p++)
                    {
#pragma HLS unroll
                        ring[2 * wsl][p] = (rent_t)y.lo.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                        ring[2 * wsl + 1][p] = (rent_t)y.hi.range(ATB_EB * p + ATB_EB - 1, ATB_EB * p);
                    }
                    if (in_step)
                        F--;
                    else
                    {
                        F = A - 1; // pairs F+1 .. A in the ring
                        mode = 2;
                        reload = true;
                    }
                }
            }
            if (++guard > 8 * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH))
            {
                end = true;
                w_id = -1;
            }
        }

        req_t d;
        d.addr = 0;
        d.ep = 0;
        d.done = true;
        req.write(d);
        pkt_t z;
    TbFinal:
        do
        {
#pragma HLS pipeline II = 1
            ATBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = words.read();
        } while (!z.last);

        if (w_id < 0)
        {
            tb_len = 0;
            return;
        }
        if (w_id < ATBWIN_TBMAX)
            traceback_out[w_id] = AL_END;
        tb_len = w_id + 1;
    }
#endif // ATBWIN_FLAT2
#endif

#ifndef FAST_ACHASE
    /** Drop-in for TracebackFixedSize<MAX_REFERENCE_LENGTH> (FAST_TBOUT=2). */
    static void TracebackAWin(TBM_PARAM(tbmat), tb_out_t &traceback_out, int ck_idx, int pe_idx, int col_idx,
                              int v_row, int v_col, idx_t &tb_len)
    {
#pragma HLS inline off
#pragma HLS dataflow
        (void)ck_idx;
        hls::stream<req_t> req("atbwin_req");
        hls::stream<pkt_t> words("atbwin_words");
#pragma HLS stream variable = req depth = 2
#pragma HLS stream variable = words depth = TBWIN_DEPTH
#ifdef ATBWIN_WORDS_BRAM
#pragma HLS bind_storage variable = words type = fifo impl = bram
#endif
#ifdef __SYNTHESIS__
        TbAReader(TBM_ARG(tbmat), req, words);
#else
        g_csim_ard.mem = &tbmat;
#ifdef TB_XBITS
        g_csim_ard.mem_x = &tbmat_x;
#endif
        g_csim_ard.req = &req;
        g_csim_ard.s.a = 0;
        g_csim_ard.s.ep = 0;
        g_csim_ard.s.started = false;
        g_csim_ard.finished = false;
#endif
#ifdef ATBWIN_FLAT
        TbADeciderFlat(req, words, traceback_out, pe_idx, col_idx, v_row, v_col, tb_len);
#else
        TbADecider(req, words, traceback_out, pe_idx, col_idx, v_row, v_col, tb_len);
#endif
    }
#endif // !FAST_ACHASE
}

#endif // DP_HLS_TB_AWIN_H
