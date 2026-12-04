/**
 * @file tb_win.h
 * @brief FAST_TBWIN: one-step-per-cycle traceback over the FAST_WF2 store, using ONE URAM read port.
 *        dphls_wf4: store words of WF_C (2 or 4) wavefronts; ring of 4 words (4*WF_C slots, slot = col & (4C-1));
 *        TB_TRIM: requests carry the strip, the reader maps logical word addresses with TB_PADDR (notes/wf4).
 *
 * Two dataflow processes (notes/tbwin/NOTES.md):
 *  - TbReader owns the store's read port. From a requested store-word address it streams words in descending
 *    address order at one per cycle (address clamped at 0), each decoded to PE_NUM 2-bit pointers per half and
 *    tagged with the request's epoch. A new request restarts the stream; a `done` request ends it with a `last` packet.
 *  - TbDecider keeps a ring of 4 store words (8 wavefronts, slot = col & 7) of decoded pointers. Each step it reads
 *    the three candidate pointers of the next cell (left / up / diag) from the registered position in parallel with
 *    StateMapping of the current pointer; the navigation then only selects. Within a strip a step moves 0 or 1 store
 *    word down, so the stream keeps up. A move up/diag from PE 0 (strip crossing) leaves the step loop: the outer
 *    loop sends a restart request (new epoch), discards stale packets until the new epoch arrives, and loads the
 *    pointer of the new cell.
 * Request writes sit in the outer loop and the step loop only reads packets (loop boundaries keep the request ->
 * reply order; see notes/chase_toy/README.md). The path output is the FAST_TBOUT=3 packing of
 * TracebackFixedSizePacked, byte-identical.
 *
 * csim: dataflow processes run sequentially in csim, so (#ifndef __SYNTHESIS__) the decider runs alone and pumps the
 * reader's per-iteration body (TbReaderIter) itself, through the same streams with a bounded FIFO depth (stale
 * packets and restarts are exercised). The concurrent version is checked by C/RTL cosim only.
 */
#ifndef DP_HLS_TB_WIN_H
#define DP_HLS_TB_WIN_H

#include <ap_int.h>
#include <hls_stream.h>
#include "dp_hls_common.h"
#include "frontend.h"
#include "tb_mem.h"

#if !defined(FAST_WF2) || !defined(FAST_TBOUT) || FAST_TBOUT != 3 || !(TB_SCHEME == 1 || TB_SCHEME == 2) || defined(TB_PORT_BITS)
#error "FAST_TBWIN needs FAST_WF2, FAST_TBOUT=3 and TB_SCHEME 1 or 2 (no TB_PORT_BITS)"
#endif

#ifndef TBWIN_DEPTH
#define TBWIN_DEPTH 8 // packet FIFO depth
#endif
#define TBWIN_NWORDS (TBMEM_SIZE / WF_C)
// decider ring: 4 store words of WF_C wavefronts (8 slots at C = 2, 16 at C = 4); slot = col & TBWIN_SMASK
#define TBWIN_SLOTS (4 * WF_C)
// TBWIN_FRP: free-running pipelines (UG1399 style=frp) on the reader and step loops (both have blocking streams)
#ifdef TBWIN_FRP
#define TBWIN_PIPE _Pragma("HLS pipeline II = 1 style = frp")
#else
#define TBWIN_PIPE _Pragma("HLS pipeline II = 1")
#endif
#define TBWIN_SMASK (TBWIN_SLOTS - 1)

namespace TbWin
{
    typedef ap_uint<2 * PE_NUM> wf_t; // one decoded wavefront: pointer (1..3) of PE p at bits [2p+1:2p]
    typedef ap_uint<2> ep_t;

    struct req_t
    {
        int addr;  // logical store-word address (col >> WF_SH)
        int ck;    // strip of the request (TB_TRIM: physical address = TB_PADDR(ck, addr))
        ep_t ep;
        bool done;
    };
    struct pkt_t
    {
        wf_t w[WF_C]; // decoded wavefronts of one store word, column C*a + s in w[s]
        ep_t ep;
        bool last;
    };

    /** Decode one packed wavefront word (bin: identity; r3: decode-all, constant byte/digit per PE). */
    inline wf_t DecodeWF(const tb_word_t &w)
    {
#pragma HLS inline
#if TB_SCHEME == 1
        return (wf_t)w;
#else
#pragma HLS array_partition variable = TB_R3_DEC_ROM type = complete
        // one 10-bit ROM lookup per byte (5 pointers), 2 x TB_R3_GROUPS lookups per store word. (Per-PE lookups
        // of the 10-bit ROM, or per-digit 2-bit ROMs, made HLS instantiate one sparse mux per PE: 72k / 348k LUT est.)
        wf_t r = 0;
        for (int g = 0; g < TB_R3_GROUPS; g++)
        {
#pragma HLS unroll
            const ap_uint<10> t = TB_R3_DEC_ROM[(ap_uint<8>)w.range(8 * g + 7, 8 * g)];
            for (int k = 0; k < 5; k++)
            {
#pragma HLS unroll
                if (5 * g + k < PE_NUM)
                    r.range(2 * (5 * g + k) + 1, 2 * (5 * g + k)) = (ap_uint<2>)(t.range(2 * k + 1, 2 * k) + 1);
            }
        }
        return r;
#endif
    }

    struct RdState
    {
        int a;
        int ck;
        ep_t ep;
        bool started;
    };

    /** One reader cycle. Returns false when a `done` request was taken (the caller then writes the last packet). */
    inline bool TbReaderIter(tb_mem_t &mem, hls::stream<req_t> &req, hls::stream<pkt_t> &words, RdState &s)
    {
#pragma HLS inline
        req_t n;
        if (req.read_nb(n))
        {
            if (n.done)
                return false;
#if defined(TB_TRIM) && TB_TRIM
            // logical address, mapped by TB_PADDR (wraps inside strip ck; words below the strip are never used)
            s.a = n.addr;
#else
            s.a = n.addr < 0 ? 0 : (n.addr > TBWIN_NWORDS - 1 ? TBWIN_NWORDS - 1 : n.addr);
#endif
            s.ck = n.ck;
            s.ep = n.ep;
            s.started = true;
        }
        if (s.started)
        {
            const tb_word2_t d = mem[TB_PADDR(s.ck, s.a)];
            pkt_t p;
            for (int k = 0; k < WF_C; k++)
            {
#pragma HLS unroll
                p.w[k] = DecodeWF((tb_word_t)d.range((k + 1) * TB_WORD_BITS - 1, k * TB_WORD_BITS));
            }
            p.ep = s.ep;
            p.last = false;
            words.write(p);
#if defined(TB_TRIM) && TB_TRIM
            s.a = s.a - 1;
#else
            s.a = s.a > 0 ? s.a - 1 : 0;
#endif
        }
        return true;
    }

    inline pkt_t LastPkt()
    {
#pragma HLS inline
        pkt_t p;
        for (int k = 0; k < WF_C; k++)
        {
#pragma HLS unroll
            p.w[k] = 0;
        }
        p.ep = 0;
        p.last = true;
        return p;
    }

#ifdef FAST_CHASE
    /*
     * FAST_CHASE (notes/chase/NOTES.md): one process owns the store (ram_s2p URAM) for the whole call. Each cycle it
     *  - applies at most one queued fill write (write port), once the traceback of the previous batch has left the
     *    slot: the fill's logical strip j goes to slot j ^ m(par) (m = CK_NUM - 1 for odd batches, 0 for even), the
     *    traceback's strip c (other parity) is in slot c ^ m(!par), so write strip j collides with traceback strip
     *    CKM - j. Blocked while the traceback is active and CKM - j <= its current request strip, taken CHASE_GD
     *    owner cycles late (covers the read/write stage skew of the pipeline: a read issued before the release may
     *    sit up to depth cycles behind a later write). The request strip never increases, so a released slot stays
     *    free; before the first request every slot of the previous batch is held (ck = CKM).
     *  - serves the TBWIN reader (one word read per cycle), with credits instead of a blocking packet write: a word is
     *    read only when a packet slot is guaranteed (CHASE_CRED = packet FIFO depth; the decider returns one token per
     *    packet it reads), so a slow decider never stalls the write side.
     * The loop ends when the fill's `last` marker, the reader's `last` packet and every credit are back.
     */
#ifndef CHASE_GD
#define CHASE_GD 8
#endif
#define CHASE_CRED TBWIN_DEPTH
#define CHASE_CKM (CK_NUM - 1)
    static_assert((CK_NUM & (CK_NUM - 1)) == 0, "FAST_CHASE: CK_NUM must be a power of two (slot = strip XOR mask)");
    typedef ap_uint<6> chase_ck_t;

    struct OwnState
    {
        chase_w_t pw;
        bool have_w;
        bool fill_done;
        chase_ck_t ck_cur;           // strip of the traceback's latest request
        bool act;                    // traceback of the previous batch still reading
        ap_uint<6 * CHASE_GD> ck_d;  // delay line of ck_cur (oldest in the top 6 bits)
        ap_uint<CHASE_GD> act_d;     // delay line of act
        RdState rd;
        bool stop;
        bool tb_done;
        ap_uint<8> cred;
        bool par;                    // parity of the batch being filled
#ifdef CHASE_GRANT
        ap_uint<6> g;                // strips granted to the fill so far (in order)
#endif
    };

    inline void OwnInit(OwnState &s, bool par, bool do_tb)
    {
#pragma HLS inline
        s.pw.addr = 0;
#ifndef CHASE_SPLIT
        s.pw.w = 0;
#endif
        s.pw.last = false;
#ifdef CHASE_COLWE
        s.pw.en = 0;
#endif
        s.have_w = false;
        s.fill_done = false;
        s.ck_cur = CHASE_CKM;
        s.act = do_tb;
        for (int i = 0; i < CHASE_GD; i++)
        {
#pragma HLS unroll
            s.ck_d.range(6 * i + 5, 6 * i) = CHASE_CKM;
            s.act_d[i] = do_tb;
        }
        s.rd.a = 0;
        s.rd.ck = 0;
        s.rd.ep = 0;
        s.rd.started = false;
        s.stop = false;
        s.tb_done = false;
        s.cred = CHASE_CRED;
        s.par = par;
#ifdef CHASE_GRANT
        s.g = 0;
#endif
    }

    inline bool OwnFinished(const OwnState &s)
    {
#pragma HLS inline
#ifdef CHASE_GRANT
        return s.fill_done && s.tb_done && s.cred == CHASE_CRED && s.g == CK_NUM;
#else
        return s.fill_done && s.tb_done && s.cred == CHASE_CRED;
#endif
    }

#ifdef CHASE_GRANT
    /*
     * CHASE_GRANT (notes/chase2): the interlock moves to strip granularity. The owner grants the fill's strips in
     * order (gq, one token per strip, CK_NUM per step) once the slot is free (same condition as the per-write
     * interlock); the fill reads grant j before it computes strip j and drains the unused grants before its `last`
     * marker. Every queued write is then applied at once (no held word, no per-write compare), so the write queue
     * never backs up and the fill may use non-blocking writes (CHASE_WNB: no stall logic in the fill pipeline).
     * csim (the whole fill runs before the owner): grants are counted and a queued write of strip j is applied only
     * once j < g, which is the order the hardware enforces.
     */
    inline void OwnWrite(chase_mem_t &mem, hls::stream<chase_w_t> &wq CHASE_DQ_ARG, hls::stream<ap_uint<1>> &gq,
                         OwnState &s)
    {
#pragma HLS inline
        const chase_ck_t ck_g = s.ck_d.range(6 * CHASE_GD - 1, 6 * (CHASE_GD - 1));
        bool gblk = s.act_d[CHASE_GD - 1] && (chase_ck_t)(CHASE_CKM - (chase_ck_t)s.g) <= ck_g;
#ifdef CHASE_MUT
        gblk = false; // mutation test: grant every strip at once (csim must mismatch)
#endif
#ifdef __SYNTHESIS__
        if (s.g != CK_NUM && !gblk && gq.write_nb(1))
            s.g = s.g + 1;
        chase_w_t c;
        if (!s.fill_done && wq.read_nb(c))
        {
            if (c.last)
                s.fill_done = true;
            else
            {
                const tb_word2_t w = dq.read(); // written by the fill together with its control word
#ifdef CHASE_COLWE
                TBMem::ColWrite(mem, c.addr ^ (s.par ? (ap_uint<16>)(CHASE_CKM * TB_WPS) : (ap_uint<16>)0), w, c.en);
#else
                mem[c.addr ^ (s.par ? (ap_uint<16>)(CHASE_CKM * TB_WPS) : (ap_uint<16>)0)] = w;
#endif
            }
        }
#else
        const ap_uint<6> j = s.pw.addr / TB_WPS;
        const bool wr = s.have_w && !s.pw.last && j < s.g;
        const bool fin = s.have_w && s.pw.last && s.g == CK_NUM;
        if (s.g != CK_NUM && !gblk)
            s.g = s.g + 1;
        if (wr)
#ifdef CHASE_COLWE
            TBMem::ColWrite(mem, s.pw.addr ^ (s.par ? (ap_uint<16>)(CHASE_CKM * TB_WPS) : (ap_uint<16>)0), dq.read(), s.pw.en);
#else
            mem[s.pw.addr ^ (s.par ? (ap_uint<16>)(CHASE_CKM * TB_WPS) : (ap_uint<16>)0)] = dq.read();
#endif
        if (fin)
        {
            s.fill_done = true;
            s.have_w = false;
        }
        else if (!s.fill_done && (!s.have_w || wr))
            s.have_w = wq.read_nb(s.pw);
#endif
    }
#else
    /** Write side: apply the held fill word if its slot is free, then take the next one. */
    inline void OwnWrite(chase_mem_t &mem, hls::stream<chase_w_t> &wq CHASE_DQ_ARG, OwnState &s)
    {
#pragma HLS inline
        const chase_ck_t j = (chase_ck_t)(s.pw.addr / TB_WPS); // logical strip of the held write
        const chase_ck_t ck_g = s.ck_d.range(6 * CHASE_GD - 1, 6 * (CHASE_GD - 1));
        bool blocked = s.act_d[CHASE_GD - 1] && (chase_ck_t)(CHASE_CKM - j) <= ck_g;
#ifdef CHASE_MUT
        blocked = false; // mutation test: no interlock (csim must mismatch)
#endif
#ifdef CHASE_SPLIT
        // the data word is read only when it is written (the fill writes it with its control word)
        const bool wr = s.have_w && !s.pw.last && !blocked && !dq.empty();
#else
        const bool wr = s.have_w && !s.pw.last && !blocked;
#endif
        const bool fin = s.have_w && s.pw.last;
        if (wr)
        {
#ifdef CHASE_SPLIT
            const tb_word2_t w = dq.read();
#else
            const tb_word2_t w = s.pw.w;
#endif
            mem[s.pw.addr ^ (s.par ? (ap_uint<16>)(CHASE_CKM * TB_WPS) : (ap_uint<16>)0)] = w;
        }
        if (fin)
        {
            s.fill_done = true;
            s.have_w = false;
        }
        else if (!s.fill_done && (!s.have_w || wr))
            s.have_w = wq.read_nb(s.pw);
    }
#endif

    /** Read side: requests, credits, one store word per cycle into the packet FIFO; the delay line. */
    inline void OwnRead(chase_mem_t &mem, hls::stream<req_t> &req, hls::stream<pkt_t> &words,
                        hls::stream<ap_uint<1>> &ret, OwnState &s)
    {
#pragma HLS inline
        ap_uint<1> tk;
        const bool got = ret.read_nb(tk);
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
                s.rd.a = n.addr;
                s.rd.ck = n.ck;
                s.rd.ep = n.ep;
                s.rd.started = true;
                s.ck_cur = n.ck;
            }
        }
        const bool do_last = s.stop && !s.tb_done;
        const bool do_rd = !s.stop && s.rd.started;
        bool push = false;
        if (s.cred != 0 && (do_last || do_rd))
        {
            // unconditional read (data unused for the last packet): the decode ROMs then take the URAM output
            // directly, as in TbReaderIter. (A `do_rd ? mem[..] : 0` mux here moved the 104 r3 decode ROMs per block
            // from BRAM to LUTs in the first chip build: +18k LUT per CU, placement failed.)
#ifdef CHASE_COLWE
            const tb_word2_t d = TBMem::ColRead(mem, TB_PADDR((s.rd.ck ^ (s.par ? 0 : CHASE_CKM)), s.rd.a));
#else
            const tb_word2_t d = mem[TB_PADDR((s.rd.ck ^ (s.par ? 0 : CHASE_CKM)), s.rd.a)];
#endif
            pkt_t p;
            for (int k = 0; k < WF_C; k++)
            {
#pragma HLS unroll
                p.w[k] = DecodeWF((tb_word_t)d.range((k + 1) * TB_WORD_BITS - 1, k * TB_WORD_BITS));
            }
            p.ep = s.rd.ep;
            p.last = do_last;
            words.write(p);
            if (do_last)
                s.tb_done = true;
            else
                s.rd.a = s.rd.a - 1;
            push = true;
        }
        s.cred = s.cred + (got ? 1 : 0) - (push ? 1 : 0);
        s.ck_d = (s.ck_d << 6) | (ap_uint<6 * CHASE_GD>)s.ck_cur;
        s.act_d = (s.act_d << 1) | (ap_uint<CHASE_GD>)(s.act ? 1 : 0);
    }

    /** The store owner process (one per block). */
    static void TbOwner(chase_mem_t &mem, hls::stream<chase_w_t> &wq CHASE_DQ_ARG CHASE_GQ_ARG, hls::stream<req_t> &req,
                        hls::stream<pkt_t> &words, hls::stream<ap_uint<1>> &ret, bool par, bool do_tb)
    {
#pragma HLS inline off
        OwnState s;
        OwnInit(s, par, do_tb);
    TbOwnLoop:
        while (!OwnFinished(s))
        {
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = mem type = inter false
#pragma HLS dependence variable = mem type = intra false
            OwnWrite(mem, wq CHASE_DQ CHASE_GQ, s);
            OwnRead(mem, req, words, ret, s);
        }
    }

    /** Decider side: read one packet and return its credit. */
    inline pkt_t RdTok(hls::stream<pkt_t> &words, hls::stream<ap_uint<1>> &ret)
    {
#pragma HLS inline
        const pkt_t p = words.read();
#ifdef CHASE_RETNB
        ret.write_nb(1); // CHASE_RETNB (notes/chase2): never full (at most CHASE_CRED tokens outstanding = its depth)
#else
        ret.write(1);
#endif
        return p;
    }
#define TBWIN_WREAD(w) RdTok(w, ret)
#define CHASE_DEC_ARGS , hls::stream<ap_uint<1>> &ret, bool do_tb
#else
#define TBWIN_WREAD(w) (w).read()
#define CHASE_DEC_ARGS
#endif

#ifndef __SYNTHESIS__
    // csim stand-in for the concurrent reader: the decider pumps it (one reader cycle per decider iteration, more
    // while it waits on an empty FIFO). Depth models the FIFO plus the reader pipeline's in-flight packets.
    struct CsimReader
    {
        tb_mem_t *mem;
        hls::stream<req_t> *req;
        RdState s;
        bool finished;
    };
    extern CsimReader g_csim_rd;
#ifdef FAST_CHASE
    // csim stand-in for the owner process: the same OwnWrite / OwnRead bodies, pumped by the decider. The whole fill
    // has already run (dataflow runs sequentially in csim), so every fill write is queued: the most aggressive writer
    // possible, held back only by the interlock. CHASE_STRESS: 0..3 write attempts per owner cycle (random).
    struct ChaseCsim
    {
        chase_mem_t *mem;
        hls::stream<chase_w_t> *wq;
#ifdef CHASE_SPLIT
        chase_d_t *dq;
#endif
#ifdef CHASE_GRANT
        hls::stream<ap_uint<1>> *gq;
#endif
        hls::stream<req_t> *req;
        hls::stream<ap_uint<1>> *ret;
        OwnState s;
    };
    extern ChaseCsim g_csim_own;
#if defined(CHASE_GRANT)
#define CSIM_DQ , *g_csim_own.dq, *g_csim_own.gq
#elif defined(CHASE_SPLIT)
#define CSIM_DQ , *g_csim_own.dq
#else
#define CSIM_DQ
#endif
    inline void CsimPump(hls::stream<pkt_t> &words)
    {
#ifdef CHASE_STRESS
        static unsigned lcg = 777u;
        lcg = lcg * 1103515245u + 12345u;
        const int nw = (lcg >> 16) % 4;
        for (int i = 0; i < nw; i++)
            OwnWrite(*g_csim_own.mem, *g_csim_own.wq CSIM_DQ, g_csim_own.s);
#else
        OwnWrite(*g_csim_own.mem, *g_csim_own.wq CSIM_DQ, g_csim_own.s);
#endif
        OwnRead(*g_csim_own.mem, *g_csim_own.req, words, *g_csim_own.ret, g_csim_own.s);
    }
#else
    inline void CsimPump(hls::stream<pkt_t> &words)
    {
        if (g_csim_rd.finished || words.size() >= TBWIN_DEPTH + 3)
            return;
        if (!TbReaderIter(*g_csim_rd.mem, *g_csim_rd.req, words, g_csim_rd.s))
        {
            words.write(LastPkt());
            g_csim_rd.finished = true;
        }
    }
#endif
#ifdef TBWIN_JITTER
    // csim stress: 0..2 reader cycles per decider iteration (starved / bursty FIFO), deterministic LCG
    inline void CsimPumpJitter(hls::stream<pkt_t> &words)
    {
        static unsigned lcg = 12345u;
        lcg = lcg * 1103515245u + 12345u;
        const int n = (lcg >> 16) % 3;
        for (int i = 0; i < n; i++)
            CsimPump(words);
    }
#define TBWIN_PUMP(w) CsimPumpJitter(w)
#else
#define TBWIN_PUMP(w) CsimPump(w)
#endif
#define TBWIN_PUMP_UNTIL_NONEMPTY(w)              \
    do                                            \
    {                                             \
        int guard_ = 0;                           \
        while ((w).empty() && guard_++ < 100000)  \
            CsimPump(w);                          \
        if ((w).empty())                          \
        {                                         \
            fprintf(stderr, "TBWIN csim: reader starved\n"); \
            exit(5);                              \
        }                                         \
    } while (0)
#else
#define TBWIN_PUMP(w)
#define TBWIN_PUMP_UNTIL_NONEMPTY(w)
#endif

    static void TbReader(tb_mem_t &mem, hls::stream<req_t> &req, hls::stream<pkt_t> &words)
    {
#pragma HLS inline off
        RdState s;
        s.a = 0;
        s.ep = 0;
        s.started = false;
    TbReadLoop:
        while (true)
        {
            TBWIN_PIPE
            if (!TbReaderIter(mem, req, words, s))
                break;
        }
        words.write(LastPkt());
    }

    /** The FAST_TBOUT=3 packing of TracebackFixedSizePacked (unguarded variant), one step. */
    inline void PackStep(tb_out_t &traceback_out, tbo_word_t &acc, tbr_t &nav_prev, int &w_id, const tbr_t nav)
    {
#pragma HLS inline
#ifdef FAST_TB3_GUARD
        if (w_id > 0)
        {
            const int pl = (w_id - 1) % FAST_TB_ROWS_PER_BEAT;
            acc.range(3 * pl + 2, 3 * pl) = nav_prev;
            if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[(w_id - 1) / FAST_TB_ROWS_PER_BEAT] = acc;
        }
#else
        const int t1 = w_id - 1;
        const int pl = t1 & (FAST_TB_ROWS_PER_BEAT - 1);
        acc.range(3 * pl + 2, 3 * pl) = nav_prev;
        if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[t1 < 0 ? 0 : t1 / FAST_TB_ROWS_PER_BEAT] = acc;
#endif
        nav_prev = nav;
        w_id++;
    }

#if defined(TBWIN_PEOH) || defined(TBWIN_DEC2)
    /** Pointer of the PE selected by one-hot `oh` from a decoded wavefront (AND-OR). */
    inline tbp_t OhSel(const wf_t &w, const ap_uint<PE_NUM> &oh)
    {
#pragma HLS inline
        ap_uint<2> r = 0;
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            r |= oh[p] ? (ap_uint<2>)w.range(2 * p + 1, 2 * p) : (ap_uint<2>)0;
        }
        return (tbp_t)r;
    }
    inline tbp_t OhSelRing(const tbp_t (&row)[PE_NUM], const ap_uint<PE_NUM> &oh)
    {
#pragma HLS inline
        ap_uint<2> r = 0;
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            r |= oh[p] ? (ap_uint<2>)row[p] : (ap_uint<2>)0;
        }
        return (tbp_t)r;
    }
#endif

    static void TbDecider(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                          int ck_idx, int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len CHASE_DEC_ARGS)
    {
#pragma HLS inline off
        tbp_t ring[TBWIN_SLOTS][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

        int ck = ck_idx;
        int pe = pe_idx;
#ifdef TBWIN_PEOH
        // TBWIN_PEOH: the PE position as a one-hot register. Every PE move is "hold" or "one up" (pe - 1, and PE 0 ->
        // PE_NUM - 1 at a strip crossing), i.e. a rotate right by one, so the 128-way ring selects are AND-OR trees on
        // registered one-hot bits (no binary pe decode with fanout 128 on the ring read).
        ap_uint<PE_NUM> pe_oh = ((ap_uint<PE_NUM>)1) << pe_idx;
#endif
        int col = col_idx;
        int v_row = v_row_in;
        int v_col = v_col_in;

        int w_id = 0;
        tbo_word_t acc = 0;
        tbr_t nav_prev = AL_END;
        TB_STATE state;
        ep_t ep = 0;
        bool first = true;
#ifdef FAST_CHASE
        bool end = !do_tb; // extra first step of a call: no traceback (done request, last packet only)
#else
        bool end = false;
#endif
        int guard = 0; // watchdog: total step-loop iterations

    TbSegLoop:
        while (!end)
        {
#pragma HLS loop_tripcount min = 17 max = 17
            // (re)start the stream at the store word of the current cell
            const int a0 = col >> WF_SH;
            req_t r;
            r.addr = a0;
            r.ck = ck;
            r.ep = ep;
            r.done = false;
            req.write(r);
            pkt_t x;
        TbDrain:
            do
            {
#pragma HLS pipeline II = 1
#pragma HLS loop_tripcount min = 1 max = 12
                TBWIN_PUMP_UNTIL_NONEMPTY(words);
                x = TBWIN_WREAD(words);
            } while (x.ep != ep || x.last);
            for (int k = 0; k < WF_C; k++)
            {
#pragma HLS unroll
                for (int p = 0; p < PE_NUM; p++)
                {
#pragma HLS unroll
                    ring[(WF_C * a0 + k) & TBWIN_SMASK][p] = (tbp_t)x.w[k].range(2 * p + 1, 2 * p);
                }
            }
            const wf_t cur = x.w[col & (WF_C - 1)];
#ifdef TBWIN_PEOH
            tbp_t ptr = OhSel(cur, pe_oh);
#else
            tbp_t ptr = (tbp_t)cur.range(2 * pe + 1, 2 * pe);
#endif
            if (first)
            {
                ALIGN_TYPE::Traceback::StateInit(ptr, state);
                first = false;
            }
            int F = a0 - 1; // next store word to insert; words F+1 .. a0 are in the ring

        TracebackLoop:
            while (true)
            {
                TBWIN_PIPE
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP / 16 max = FAST_TB_TRIP / 16
#endif
                TBWIN_PUMP(words);
                const int A = col >> WF_SH;
                // candidates of the next cell, from the registered position (independent of this step's pointer)
                const ap_uint<WF_SH + 2> s1 = (ap_uint<WF_SH + 2>)(col - 1);
                const ap_uint<WF_SH + 2> s2 = (ap_uint<WF_SH + 2>)(col - 2);
#ifdef TBWIN_PEOH
                const ap_uint<PE_NUM> pm1_oh = (pe_oh >> 1) | (pe_oh << (PE_NUM - 1)); // rotate right = pe - 1 (mod PE)
                const bool pe_is0 = pe_oh[0];
                // select by PE first (one-hot AND-OR per slot: 2 x 16 results), then by slot (col's low bits drive
                // three 16:1 muxes of 2 bits instead of 128 x 3 slot muxes)
                tbp_t by_pe[TBWIN_SLOTS], by_pm1[TBWIN_SLOTS];
#pragma HLS array_partition variable = by_pe type = complete
#pragma HLS array_partition variable = by_pm1 type = complete
                for (int r = 0; r < TBWIN_SLOTS; r++)
                {
#pragma HLS unroll
                    by_pe[r] = OhSelRing(ring[r], pe_oh);
                    by_pm1[r] = OhSelRing(ring[r], pm1_oh);
                }
                const tbp_t c_left = by_pe[s1];
                const tbp_t c_up = by_pm1[s1];
                const tbp_t c_diag = by_pm1[s2];
#else
                const int pm1 = (pe == 0) ? PE_NUM - 1 : pe - 1;
                const bool pe_is0 = (pe == 0);
                const tbp_t c_left = ring[s1][pe];
                const tbp_t c_up = ring[s1][pm1];
                const tbp_t c_diag = ring[s2][pm1];
#endif
                const bool ready = (F <= A - 2); // words A and A-1 present
                bool leave = false;
                if (ready)
                {
                    tbr_t nav;
                    ALIGN_TYPE::Traceback::StateMapping(ptr, state, nav);
                    PackStep(traceback_out, acc, nav_prev, w_id, nav);
                    if (v_row <= 0 || v_col <= 0)
                    {
                        end = true;
                        leave = true;
                    }
                    else if (nav == AL_INS)
                    {
                        col--;
                        v_col--;
                        ptr = c_left;
                    }
                    else if (pe_is0)
                    {
                        // up / diag from PE 0: previous strip (NextAddressFixedSize), restart the stream
                        col = col - TB_VCW - (nav == AL_MMI ? 1 : 0);
                        pe = PE_NUM - 1;
                        ck--;
#ifdef TBWIN_PEOH
                        pe_oh = pm1_oh;
#endif
                        v_row--;
                        if (nav == AL_MMI)
                            v_col--;
                        leave = true;
                    }
                    else if (nav == AL_DEL)
                    {
                        col--;
                        pe--;
#ifdef TBWIN_PEOH
                        pe_oh = pm1_oh;
#endif
                        v_row--;
                        ptr = c_up;
                    }
                    else
                    {
                        col -= 2;
                        pe--;
#ifdef TBWIN_PEOH
                        pe_oh = pm1_oh;
#endif
                        v_row--;
                        v_col--;
                        ptr = c_diag;
                    }
                }
                // insert the next streamed word unless that would overwrite word A (decided on the registered A)
                if (F >= A - 3)
                {
                    TBWIN_PUMP_UNTIL_NONEMPTY(words);
                    const pkt_t y = TBWIN_WREAD(words);
                    const ap_uint<2> sl = (ap_uint<2>)F;
                    for (int k = 0; k < WF_C; k++)
                    {
#pragma HLS unroll
                        for (int p = 0; p < PE_NUM; p++)
                        {
#pragma HLS unroll
                            ring[WF_C * sl + k][p] = (tbp_t)y.w[k].range(2 * p + 1, 2 * p);
                        }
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
        d.ck = 0;
        d.ep = 0;
        d.done = true;
        req.write(d);
        pkt_t z;
    TbFinal:
        do
        {
#pragma HLS pipeline II = 1
            TBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = TBWIN_WREAD(words);
        } while (!z.last);
#ifdef FAST_CHASE
        if (!do_tb)
        {
            tb_len = 0;
            return;
        }
#endif

        if (w_id < 0)
        {
            tb_len = 0;
            return;
        }
        // last step's code (the loop runs at least once), then the terminator (as TracebackFixedSizePacked)
        const int pl = (w_id - 1) % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * pl + 2, 3 * pl) = nav_prev;
        if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[(w_id - 1) / FAST_TB_ROWS_PER_BEAT] = acc;
        const int lane = w_id % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * lane + 2, 3 * lane) = AL_END;
        traceback_out[w_id / FAST_TB_ROWS_PER_BEAT] = acc;
        tb_len = w_id + 1;
    }


#ifdef TBWIN_DEC2
    /**
     * TBWIN_DEC2 (notes/wf4 "Placement / fanout"): a smaller decider. Routed, the TbDecider was 13.2k LUT / 10.9k FF of
     * the 32.4k-LUT block. Changes vs TbDecider:
     *  - only TracebackLoop touches the ring, and it has ONE write source: the streamed packet, written at word slot
     *    F & 3 (CE-only flip-flops, no data mux). The segment start no longer drains in a separate loop nor loads the
     *    ring at a variable slot: TracebackLoop discards stale-epoch packets itself (F does not move), and loads the
     *    current pointer (`need_ptr`) from the ring once word A is in (one extra cycle per strip restart).
     *  - PE position one-hot (as TBWIN_PEOH), selects PE-first then slot.
     * Request writes stay in the outer loop (request -> reply order).
     */
    static void TbDecider2(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                           int ck_idx, int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len CHASE_DEC_ARGS)
    {
#pragma HLS inline off
        int ck = ck_idx;
        int col = col_idx;
        int v_row = v_row_in;
        int v_col = v_col_in;
        ap_uint<PE_NUM> pe_oh = ((ap_uint<PE_NUM>)1) << pe_idx;

        int w_id = 0;
        tbo_word_t acc = 0;
        tbr_t nav_prev = AL_END;
        TB_STATE state;
        ep_t ep = 0;
        bool first = true;
#ifdef FAST_CHASE
        bool end = !do_tb; // extra first step of a call: no traceback (done request, last packet only)
#else
        bool end = false;
#endif
        int guard = 0;
        tbp_t ptr = 0;
        // only TracebackLoop touches the ring (a function-local static would be shared by the block instances)
        tbp_t ring[TBWIN_SLOTS][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

    TbSegLoop:
        while (!end)
        {
#pragma HLS loop_tripcount min = 17 max = 17
            req_t r;
            r.addr = col >> WF_SH;
            r.ck = ck;
            r.ep = ep;
            r.done = false;
            req.write(r);
            int F = col >> WF_SH; // next store word to insert; words F+1 .. A are in the ring
            bool need_ptr = true;

        TracebackLoop:
            while (true)
            {
                TBWIN_PIPE
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP / 16 max = FAST_TB_TRIP / 16
#endif
                TBWIN_PUMP(words);
                const int A = col >> WF_SH;
                const ap_uint<WF_SH + 2> s0 = (ap_uint<WF_SH + 2>)col;
                const ap_uint<WF_SH + 2> s1 = (ap_uint<WF_SH + 2>)(col - 1);
                const ap_uint<WF_SH + 2> s2 = (ap_uint<WF_SH + 2>)(col - 2);
                const ap_uint<PE_NUM> pm1_oh = (pe_oh >> 1) | (pe_oh << (PE_NUM - 1)); // rotate right = pe - 1 (mod PE)
                const bool pe_is0 = pe_oh[0];
                tbp_t by_pe[TBWIN_SLOTS], by_pm1[TBWIN_SLOTS];
#pragma HLS array_partition variable = by_pe type = complete
#pragma HLS array_partition variable = by_pm1 type = complete
                for (int q = 0; q < TBWIN_SLOTS; q++)
                {
#pragma HLS unroll
                    by_pe[q] = OhSelRing(ring[q], pe_oh);
                    by_pm1[q] = OhSelRing(ring[q], pm1_oh);
                }
                const tbp_t c_self = by_pe[s0];
                const tbp_t c_left = by_pe[s1];
                const tbp_t c_up = by_pm1[s1];
                const tbp_t c_diag = by_pm1[s2];
                bool leave = false;
                if (need_ptr)
                {
                    if (F <= A - 1) // word A present: load the current cell's pointer
                    {
                        ptr = c_self;
                        if (first)
                        {
                            ALIGN_TYPE::Traceback::StateInit(c_self, state);
                            first = false;
                        }
                        need_ptr = false;
                    }
                }
                else if (F <= A - 2) // words A and A-1 present
                {
                    tbr_t nav;
                    ALIGN_TYPE::Traceback::StateMapping(ptr, state, nav);
                    PackStep(traceback_out, acc, nav_prev, w_id, nav);
                    if (v_row <= 0 || v_col <= 0)
                    {
                        end = true;
                        leave = true;
                    }
                    else if (nav == AL_INS)
                    {
                        col--;
                        v_col--;
                        ptr = c_left;
                    }
                    else if (pe_is0)
                    {
                        col = col - TB_VCW - (nav == AL_MMI ? 1 : 0);
                        ck--;
                        pe_oh = pm1_oh;
                        v_row--;
                        if (nav == AL_MMI)
                            v_col--;
                        leave = true;
                    }
                    else if (nav == AL_DEL)
                    {
                        col--;
                        pe_oh = pm1_oh;
                        v_row--;
                        ptr = c_up;
                    }
                    else
                    {
                        col -= 2;
                        pe_oh = pm1_oh;
                        v_row--;
                        v_col--;
                        ptr = c_diag;
                    }
                }
                // take the next streamed word unless that would overwrite word A (registered A); stale epochs dropped
                if (F >= A - 3)
                {
                    TBWIN_PUMP_UNTIL_NONEMPTY(words);
                    const pkt_t y = TBWIN_WREAD(words);
                    if (y.ep == ep)
                    {
                        const ap_uint<2> sl = (ap_uint<2>)F;
                        for (int k = 0; k < WF_C; k++)
                        {
#pragma HLS unroll
                            for (int p = 0; p < PE_NUM; p++)
                            {
#pragma HLS unroll
                                ring[WF_C * sl + k][p] = (tbp_t)y.w[k].range(2 * p + 1, 2 * p);
                            }
                        }
                        F--;
                    }
                }
                if (++guard > 8 * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH))
                {
                    end = true;
                    w_id = -1;
                    leave = true;
                }
                if (leave)
                    break;
            }
            ep++;
        }

        req_t d;
        d.addr = 0;
        d.ck = 0;
        d.ep = 0;
        d.done = true;
        req.write(d);
        pkt_t z;
    TbFinal:
        do
        {
#pragma HLS pipeline II = 1
            TBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = TBWIN_WREAD(words);
        } while (!z.last);
#ifdef FAST_CHASE
        if (!do_tb)
        {
            tb_len = 0;
            return;
        }
#endif

        if (w_id < 0)
        {
            tb_len = 0;
            return;
        }
        const int pl = (w_id - 1) % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * pl + 2, 3 * pl) = nav_prev;
        if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[(w_id - 1) / FAST_TB_ROWS_PER_BEAT] = acc;
        const int lane = w_id % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * lane + 2, 3 * lane) = AL_END;
        traceback_out[w_id / FAST_TB_ROWS_PER_BEAT] = acc;
        tb_len = w_id + 1;
    }
#endif

#if defined(TBWIN_DEC3) && defined(FAST_CHASE)
    /**
     * TBWIN_DEC3 (dphls_lclk, notes/longclk): TbDecider2 with the SWG FLAT2 fixes ported (notes/swg_lean2). The NW-long
     * chip's TbDecider2 paths (27 of the top 50 at 203.9 MHz) are col / guard -> v_col, ring, w_id, pe_oh, v_row and the
     * words-BRAM read enable, through 32-bit F / A compares and the 32-bit guard compare. Changes (values unchanged):
     *  - D = A - F (words F+1 .. A issued to the ring; F = next word to take) replaces F <= A-1 / F <= A-2 / F >= A-3:
     *    need_ptr: committed D >= 1, step: committed D >= 2, read: D <= 3; committed = D - pv. F & 3 kept in F2.
     *    A step lowers A by dA (diag 1; INS / DEL 1 iff col is even), so D' = D - dA + take.
     *  - registered insert: a taken packet is held (pv, one-hot slot poh, packet pk loaded every iteration) and written
     *    into the ring in the NEXT iteration after that iteration's ring reads (ring CEs from poh only). +1 cycle per
     *    strip restart (word A becomes visible one iteration later).
     *  - packet read non-blocking (read_nb; a missing packet only delays), credit returned per packet read.
     *  - narrow col / v_row / v_col / w_id / guard; guard failure sets gfail (no w_id = -1 write).
     *  - TbFinal exits on a registered copy of `last` (+1 cycle per traceback; no BRAM dout -> exit -> final-write path).
     * Mutant TBWIN_DEC3_MUT: step / pointer load ignore the pending insert (must mismatch in csim).
     */
    template <typename WT>
    inline void PackStepN(tb_out_t &traceback_out, tbo_word_t &acc, tbr_t &nav_prev, WT &w_id, const tbr_t nav)
    {
#pragma HLS inline
        const WT t1 = w_id - 1;
        const ap_uint<8> pl = (ap_uint<8>)(t1 & (FAST_TB_ROWS_PER_BEAT - 1));
        acc.range(3 * pl + 2, 3 * pl) = nav_prev;
        if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[t1 < 0 ? 0 : (int)(t1 / FAST_TB_ROWS_PER_BEAT)] = acc;
        nav_prev = nav;
        w_id++;
    }

    static void TbDecider3(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                           int ck_idx, int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len CHASE_DEC_ARGS)
    {
#pragma HLS inline off
        typedef ap_int<16> col_t;  // wavefront index inside a strip (0 .. L + PE - 2, briefly < 0 at the path end)
        typedef ap_int<14> vrc_t;  // v_row / v_col (<= L)
        typedef ap_int<18> wid_t;  // <= the guard bound
        typedef ap_uint<17> grd_t; // 8 (Lq + Lr) = 32,768 at L 2048
        static_assert(8L * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) < (1L << 16), "TBWIN_DEC3: guard / w_id width");
        static_assert(MAX_REFERENCE_LENGTH + PE_NUM < (1 << 14) && MAX_QUERY_LENGTH < (1 << 12), "TBWIN_DEC3: col / v width");
        int ck = ck_idx;
        col_t col = col_idx;
        vrc_t v_row = v_row_in;
        vrc_t v_col = v_col_in;
        ap_uint<PE_NUM> pe_oh = ((ap_uint<PE_NUM>)1) << pe_idx;

        wid_t w_id = 0;
        tbo_word_t acc = 0;
        tbr_t nav_prev = AL_END;
        TB_STATE state;
        ep_t ep = 0;
        bool first = true;
        bool end = !do_tb; // extra first step of a call: no traceback (done request, last packet only)
        bool gfail = false;
        grd_t guard = 0;
        tbp_t ptr = 0;
        tbp_t ring[TBWIN_SLOTS][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

    TbSegLoop:
        while (!end)
        {
#pragma HLS loop_tripcount min = 17 max = 17
            req_t r;
            r.addr = (int)(col >> WF_SH);
            r.ck = ck;
            r.ep = ep;
            r.done = false;
            req.write(r);
            ap_uint<3> D = 0;                                  // A - F
            ap_uint<2> F2 = (ap_uint<2>)(col >> WF_SH);        // F & 3 (F = A at the segment start)
            bool need_ptr = true;
            bool pv = false;                                   // pending insert valid
            ap_uint<4> poh = 0;                                // pending insert: one-hot word slot
            pkt_t pk;                                          // pending packet (loaded every iteration)
#ifndef __SYNTHESIS__
            for (int k = 0; k < WF_C; k++) pk.w[k] = 0;
            pk.ep = 0;
            pk.last = false;
#endif

        TracebackLoop:
            while (true)
            {
                TBWIN_PIPE
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP / 16 max = FAST_TB_TRIP / 16
#endif
                TBWIN_PUMP(words);
                const ap_uint<WF_SH + 2> s0 = (ap_uint<WF_SH + 2>)col;
                const ap_uint<WF_SH + 2> s1 = (ap_uint<WF_SH + 2>)(col - 1);
                const ap_uint<WF_SH + 2> s2 = (ap_uint<WF_SH + 2>)(col - 2);
                const ap_uint<PE_NUM> pm1_oh = (pe_oh >> 1) | (pe_oh << (PE_NUM - 1)); // rotate right = pe - 1 (mod PE)
                const bool pe_is0 = pe_oh[0];
                tbp_t by_pe[TBWIN_SLOTS], by_pm1[TBWIN_SLOTS];
#pragma HLS array_partition variable = by_pe type = complete
#pragma HLS array_partition variable = by_pm1 type = complete
                for (int q = 0; q < TBWIN_SLOTS; q++)
                {
#pragma HLS unroll
                    by_pe[q] = OhSelRing(ring[q], pe_oh);
                    by_pm1[q] = OhSelRing(ring[q], pm1_oh);
                }
                const tbp_t c_self = by_pe[s0];
                const tbp_t c_left = by_pe[s1];
                const tbp_t c_up = by_pm1[s1];
                const tbp_t c_diag = by_pm1[s2];
#ifdef TBWIN_DEC3_MUT
                const bool have_a = D >= 1, have_a1 = D >= 2; // mutation test: the pending insert counted as present
#else
                const bool have_a = pv ? (D >= 2) : (D >= 1);  // word A committed
                const bool have_a1 = pv ? (D >= 3) : (D >= 2); // words A and A-1 committed
#endif
                const bool do_rd = (D <= 3);                   // registered D
                bool leave = false;
                ap_uint<1> dA = 0;
                if (need_ptr)
                {
                    if (have_a)
                    {
                        ptr = c_self;
                        if (first)
                        {
                            ALIGN_TYPE::Traceback::StateInit(c_self, state);
                            first = false;
                        }
                        need_ptr = false;
                    }
                }
                else if (have_a1)
                {
                    tbr_t nav;
                    ALIGN_TYPE::Traceback::StateMapping(ptr, state, nav);
                    PackStepN(traceback_out, acc, nav_prev, w_id, nav);
                    if (v_row <= 0 || v_col <= 0)
                    {
                        end = true;
                        leave = true;
                    }
                    else if (nav == AL_INS)
                    {
                        dA = !col[0];
                        col--;
                        v_col--;
                        ptr = c_left;
                    }
                    else if (pe_is0)
                    {
                        col = col - TB_VCW - (nav == AL_MMI ? 1 : 0);
                        ck--;
                        pe_oh = pm1_oh;
                        v_row--;
                        if (nav == AL_MMI)
                            v_col--;
                        leave = true;
                    }
                    else if (nav == AL_DEL)
                    {
                        dA = !col[0];
                        col--;
                        pe_oh = pm1_oh;
                        v_row--;
                        ptr = c_up;
                    }
                    else
                    {
                        dA = 1;
                        col -= 2;
                        pe_oh = pm1_oh;
                        v_row--;
                        v_col--;
                        ptr = c_diag;
                    }
                }
                // commit last iteration's insert, after this iteration's ring reads (CEs from the poh register)
                for (int q = 0; q < 4; q++)
                {
#pragma HLS unroll
                    if (poh[q])
                    {
                        for (int k = 0; k < WF_C; k++)
                        {
#pragma HLS unroll
                            for (int p = 0; p < PE_NUM; p++)
                            {
#pragma HLS unroll
                                ring[WF_C * q + k][p] = (tbp_t)pk.w[k].range(2 * p + 1, 2 * p);
                            }
                        }
                    }
                }
                // next streamed word unless that could overwrite word A (D <= 3); stale epochs dropped
                pkt_t y;
#ifndef __SYNTHESIS__
                for (int k = 0; k < WF_C; k++) y.w[k] = 0;
                y.ep = 0;
                y.last = false;
#endif
                bool got = false;
                if (do_rd)
                    got = words.read_nb(y);
                if (got)
                    ret.write_nb(1); // CHASE_RETNB: never full (at most CHASE_CRED tokens outstanding = its depth)
                const bool tk = got && y.ep == ep;
                pv = tk;
                poh = tk ? (ap_uint<4>)(1u << F2) : (ap_uint<4>)0;
                pk = y;
                D = D - dA + (tk ? 1 : 0);
                if (tk)
                    F2--;
                if (++guard > (grd_t)(8 * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH)))
                {
                    end = true;
                    gfail = true;
                    leave = true;
                }
                if (leave)
                    break;
            }
            ep++;
        }

        req_t d;
        d.addr = 0;
        d.ck = 0;
        d.ep = 0;
        d.done = true;
        req.write(d);
        pkt_t z;
        bool zl = false;
    TbFinal:
        while (true)
        {
#pragma HLS pipeline II = 1
            if (zl)
                break;
            TBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = TBWIN_WREAD(words);
            zl = z.last;
        }
        if (!do_tb || gfail)
        {
            tb_len = 0;
            return;
        }
        const int wi = (int)w_id;
        const int pl = (wi - 1) % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * pl + 2, 3 * pl) = nav_prev;
        if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[(wi - 1) / FAST_TB_ROWS_PER_BEAT] = acc;
        const int lane = wi % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * lane + 2, 3 * lane) = AL_END;
        traceback_out[wi / FAST_TB_ROWS_PER_BEAT] = acc;
        tb_len = wi + 1;
    }
#endif

#ifndef FAST_CHASE
    /** Drop-in for TracebackFixedSizePacked<TB_VCW> (FAST_TBOUT=3). */
    static void TracebackWin(tb_mem_t &tbmat, tb_out_t &traceback_out, int ck_idx, int pe_idx, int col_idx,
                             int v_row, int v_col, idx_t &tb_len)
    {
#pragma HLS inline off
#pragma HLS dataflow
        hls::stream<req_t> req("tbwin_req");
        hls::stream<pkt_t> words("tbwin_words");
#pragma HLS stream variable = req depth = 2
#pragma HLS stream variable = words depth = TBWIN_DEPTH
#ifdef TBWIN_SRL
        // the 4-wavefront packet (1,027 b) took 58 RAMB18 per block as a BRAM FIFO; shift-register FIFO instead
#pragma HLS bind_storage variable = words type = fifo impl = srl
#endif
#ifdef __SYNTHESIS__
        TbReader(tbmat, req, words);
#else
        g_csim_rd.mem = &tbmat;
        g_csim_rd.req = &req;
        g_csim_rd.s.a = 0;
        g_csim_rd.s.ck = 0;
        g_csim_rd.s.ep = 0;
        g_csim_rd.s.started = false;
        g_csim_rd.finished = false;
#endif
#ifdef TBWIN_DEC2
        TbDecider2(req, words, traceback_out, ck_idx, pe_idx, col_idx, v_row, v_col, tb_len);
#else
        TbDecider(req, words, traceback_out, ck_idx, pe_idx, col_idx, v_row, v_col, tb_len);
#endif
    }
#endif
}

#endif // DP_HLS_TB_WIN_H
