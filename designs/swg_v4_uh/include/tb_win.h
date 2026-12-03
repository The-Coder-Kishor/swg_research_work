/**
 * @file tb_win.h
 * @brief FAST_TBWIN: one-step-per-cycle traceback over the FAST_WF2 store, using ONE URAM read port.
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
#define TBWIN_NWORDS (TBMEM_SIZE / 2)

namespace TbWin
{
    typedef ap_uint<2 * PE_NUM> wf_t; // one decoded wavefront: pointer (1..3) of PE p at bits [2p+1:2p]
    typedef ap_uint<2> ep_t;

    struct req_t
    {
        int addr;  // logical store-word address
        ep_t ep;
        bool done;
    };
    struct pkt_t
    {
        wf_t lo, hi; // even column, odd column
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
            s.a = n.addr < 0 ? 0 : (n.addr > TBWIN_NWORDS - 1 ? TBWIN_NWORDS - 1 : n.addr);
            s.ep = n.ep;
            s.started = true;
        }
        if (s.started)
        {
            const tb_word2_t d = mem[TB_WADDR(s.a)];
            pkt_t p;
            p.lo = DecodeWF((tb_word_t)d.range(TB_WORD_BITS - 1, 0));
            p.hi = DecodeWF((tb_word_t)d.range(2 * TB_WORD_BITS - 1, TB_WORD_BITS));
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
#pragma HLS pipeline II = 1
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

    static void TbDecider(hls::stream<req_t> &req, hls::stream<pkt_t> &words, tb_out_t &traceback_out,
                          int pe_idx, int col_idx, int v_row_in, int v_col_in, idx_t &tb_len)
    {
#pragma HLS inline off
        tbp_t ring[8][PE_NUM];
#pragma HLS array_partition variable = ring type = complete dim = 0

        int pe = pe_idx;
        int col = col_idx;
        int v_row = v_row_in;
        int v_col = v_col_in;

        int w_id = 0;
        tbo_word_t acc = 0;
        tbr_t nav_prev = AL_END;
        TB_STATE state;
        ep_t ep = 0;
        bool first = true;
        bool end = false;
        int guard = 0; // watchdog: total step-loop iterations

    TbSegLoop:
        while (!end)
        {
#pragma HLS loop_tripcount min = 17 max = 17
            // (re)start the stream at the store word of the current cell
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
                TBWIN_PUMP_UNTIL_NONEMPTY(words);
                x = words.read();
            } while (x.ep != ep || x.last);
            for (int p = 0; p < PE_NUM; p++)
            {
#pragma HLS unroll
                ring[(2 * a0) & 7][p] = (tbp_t)x.lo.range(2 * p + 1, 2 * p);
                ring[(2 * a0 + 1) & 7][p] = (tbp_t)x.hi.range(2 * p + 1, 2 * p);
            }
            const wf_t cur = (col & 1) ? x.hi : x.lo;
            tbp_t ptr = (tbp_t)cur.range(2 * pe + 1, 2 * pe);
            if (first)
            {
                ALIGN_TYPE::Traceback::StateInit(ptr, state);
                first = false;
            }
            int F = a0 - 1; // next store word to insert; words F+1 .. a0 are in the ring

        TracebackLoop:
            while (true)
            {
#pragma HLS pipeline II = 1
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP / 16 max = FAST_TB_TRIP / 16
#endif
                TBWIN_PUMP(words);
                const int A = col >> 1;
                // candidates of the next cell, from the registered position (independent of this step's pointer)
                const ap_uint<3> s1 = (ap_uint<3>)(col - 1);
                const ap_uint<3> s2 = (ap_uint<3>)(col - 2);
                const int pm1 = (pe == 0) ? PE_NUM - 1 : pe - 1;
                const tbp_t c_left = ring[s1][pe];
                const tbp_t c_up = ring[s1][pm1];
                const tbp_t c_diag = ring[s2][pm1];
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
                    else if (pe == 0)
                    {
                        // up / diag from PE 0: previous strip (NextAddressFixedSize), restart the stream
                        col = col - TB_VCW - (nav == AL_MMI ? 1 : 0);
                        pe = PE_NUM - 1;
                        v_row--;
                        if (nav == AL_MMI)
                            v_col--;
                        leave = true;
                    }
                    else if (nav == AL_DEL)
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
                // insert the next streamed word unless that would overwrite word A (decided on the registered A)
                if (F >= A - 3)
                {
                    TBWIN_PUMP_UNTIL_NONEMPTY(words);
                    const pkt_t y = words.read();
                    const ap_uint<2> sl = (ap_uint<2>)F;
                    for (int p = 0; p < PE_NUM; p++)
                    {
#pragma HLS unroll
                        ring[2 * sl][p] = (tbp_t)y.lo.range(2 * p + 1, 2 * p);
                        ring[2 * sl + 1][p] = (tbp_t)y.hi.range(2 * p + 1, 2 * p);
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
            TBWIN_PUMP_UNTIL_NONEMPTY(words);
            z = words.read();
        } while (!z.last);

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

    /** Drop-in for TracebackFixedSizePacked<TB_VCW> (FAST_TBOUT=3). */
    static void TracebackWin(tb_mem_t &tbmat, tb_out_t &traceback_out, int ck_idx, int pe_idx, int col_idx,
                             int v_row, int v_col, idx_t &tb_len)
    {
#pragma HLS inline off
#pragma HLS dataflow
        (void)ck_idx;
        hls::stream<req_t> req("tbwin_req");
        hls::stream<pkt_t> words("tbwin_words");
#pragma HLS stream variable = req depth = 2
#pragma HLS stream variable = words depth = TBWIN_DEPTH
#ifdef __SYNTHESIS__
        TbReader(tbmat, req, words);
#else
        g_csim_rd.mem = &tbmat;
        g_csim_rd.req = &req;
        g_csim_rd.s.a = 0;
        g_csim_rd.s.ep = 0;
        g_csim_rd.s.started = false;
        g_csim_rd.finished = false;
#endif
        TbDecider(req, words, traceback_out, pe_idx, col_idx, v_row, v_col, tb_len);
    }
}

#endif // DP_HLS_TB_WIN_H
