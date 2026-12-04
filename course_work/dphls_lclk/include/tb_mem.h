/**
 * @file tb_mem.h
 * @brief Traceback-pointer memory layer, selectable at compile time (the only thing that differs
 *        between the three designs compared in this study).
 *
 * TB_SCHEME 0 (perpe): DP-HLS default. tbp_t mem[PE_NUM][TBMEM_SIZE], cyclic-partitioned so every PE
 *                      owns one 2-bit-wide bank; each PE writes its own bank every wavefront.
 * TB_SCHEME 1 (bin)  : binary-merged. All PEs write the same address each wavefront, so their 2-bit
 *                      pointers are concatenated into one word of 2*PE_NUM bits: ap_uint<2*PE> mem[TBMEM_SIZE].
 *                      Cell of PE p sits at bits [2p+1:2p].
 * TB_SCHEME 2 (r3)   : radix-3-merged. Same single wide word, but PEs are grouped in fives and each group
 *                      is stored as one byte b = d0 + 3 d1 + 9 d2 + 27 d3 + 81 d4 (d = tbp - 1 in {0,1,2}).
 *                      Word = 8*ceil(PE_NUM/5) bits; PE p -> byte p/5, digit p%5. A short last group is
 *                      padded with zero digits.
 *
 * Only global-linear style pointers are supported in schemes 1/2: tbp_t is 2 bits with live values
 * {1,2,3} (TB_LEFT, TB_DIAG, TB_UP); 0 (TB_PH) is never produced by the PE for a valid cell.
 *
 * Every word address is written exactly once per alignment (p_col_offset strictly increases within a
 * chunk and chunks occupy disjoint address ranges), so the merged schemes write the whole word
 * unconditionally; cells of predicated-off PEs hold don't-care values that traceback never reads.
 *
 * Optional TB_IMPL: 0 = tool default (auto), 1 = BRAM, 2 = URAM, 3 = LUTRAM (bind_storage on the memory).
 */
#ifndef DP_HLS_TB_MEM_H
#define DP_HLS_TB_MEM_H

#include <ap_int.h>
#include "dp_hls_common.h"
#include "tb_r3_tables.h"

#ifndef TB_SCHEME
#define TB_SCHEME 0
#endif
#ifndef TB_IMPL
#define TB_IMPL 0
#endif

#define TB_R3_GROUPS ((PE_NUM + 4) / 5)

#if TB_SCHEME == 0
typedef tbp_t tb_mem_t[PE_NUM][TBMEM_SIZE];
#elif TB_SCHEME == 1 || TB_SCHEME == 2
#if TB_SCHEME == 1
#define TB_WORD_BITS (2 * PE_NUM)
#else
#define TB_WORD_BITS (8 * TB_R3_GROUPS)
#endif
typedef ap_uint<TB_WORD_BITS> tb_word_t;
#if defined(FAST_WF2)
#ifdef TB_PORT_BITS
#error "FAST_WF2 does not support TB_PORT_BITS"
#endif
// FAST_WF2: WF_C wavefronts per store word (2, or 4 with FAST_WF4; column col at bits [(col % C + 1) * WB - 1 :
// (col % C) * WB]), depth TBMEM_SIZE / WF_C. (The name tb_word2_t is kept for the multi-wavefront store word.)
typedef ap_uint<WF_C * TB_WORD_BITS> tb_word2_t;
typedef tb_word2_t tb_mem_t[TBMEM_SIZE / WF_C];
#elif !defined(TB_PORT_BITS)
typedef tb_word_t tb_mem_t[TBMEM_SIZE];
#else
// E6 "shared write port": the memory is TB_PORT_BITS wide; one wavefront word is written as TB_NSUB
// consecutive sub-words (TB_NSUB writes per wavefront on one port => wavefront II = TB_NSUB).
#if TB_PORT_BITS % 8 != 0
#error "TB_PORT_BITS must be a multiple of 8 (an r3 byte must not straddle sub-words)"
#endif
#define TB_NSUB ((TB_WORD_BITS + TB_PORT_BITS - 1) / TB_PORT_BITS)
typedef ap_uint<TB_PORT_BITS> tb_port_t;
typedef tb_port_t tb_mem_t[TBMEM_SIZE * TB_NSUB];
#endif
#else
#error "TB_SCHEME must be 0 (perpe), 1 (bin) or 2 (r3)"
#endif

// FAST_CHASE (notes/chase/NOTES.md): the fill does not touch the store; it sends (logical physical-address, word)
// to the store's owner process (TbWin::TbOwner), which maps the strip to its slot for the batch parity, applies the
// write once the traceback of the previous batch has left that slot, and serves the traceback's reads.
#ifdef FAST_CHASE
#if defined(CHASE_WNB) && !defined(CHASE_GRANT)
#error "CHASE_WNB needs CHASE_GRANT"
#endif
#if !defined(FAST_WF4) || !defined(TB_TRIM) || !TB_TRIM || !defined(FAST_TBWIN)
#error "FAST_CHASE needs FAST_WF4, TB_TRIM=1 and FAST_TBWIN"
#endif
#include <hls_stream.h>
#ifdef CHASE_SPLIT
// CHASE_SPLIT (notes/chase2): the write queue is split into a narrow control stream (address + `last`, held by the
// owner while the interlock blocks it) and the wide data stream (one write site; the owner reads it only when the
// word is written to the store). No 849-b held word in the owner; the `last` marker never muxes the wide word.
#ifdef CHASE_COLWE
// CHASE_COLWE (notes/chase3_p256): the chasing store is TB_NCOL separate 72-bit URAM columns (9 r3 bytes = 45 PEs of
// one slot each) with their own write enables; the TB_TRIM tail word writes only the columns at or above the fold
// boundary, so the fill keeps just the boundary column of each head word (not the whole head word).
#if TB_SCHEME != 2 || !defined(WF4_C2) || !defined(CHASE_SPLIT)
#error "CHASE_COLWE needs TB_SCHEME=2 (r3), WF4_C2 and CHASE_SPLIT"
#endif
#define TB_CGRP 9                                           // r3 bytes per store column (URAM width 72)
#define TB_CPE (5 * TB_CGRP)                                // PEs per store column
#define TB_NCS ((TB_R3_GROUPS + TB_CGRP - 1) / TB_CGRP)     // store columns per slot (wavefront)
#define TB_NCOL (WF_C * TB_NCS)
typedef ap_uint<8 * TB_CGRP> tb_col_t;
typedef ap_uint<TB_NCOL> chase_en_t;
#endif
struct chase_w_t
{
    ap_uint<16> addr;
    bool last;
#ifdef CHASE_COLWE
    chase_en_t en;  // store columns to write (column sl * TB_NCS + c = slot sl, r3 bytes 9c .. 9c + 8)
#endif
};
typedef hls::stream<tb_word2_t> chase_d_t;
#define CHASE_DQ_ARG , chase_d_t &dq
#define CHASE_DQ , dq
#ifdef CHASE_GRANT
#define CHASE_GQ_ARG , hls::stream<ap_uint<1>> &gq
#define CHASE_GQ , gq
#endif
#else
#ifdef CHASE_GRANT
#error "CHASE_GRANT needs CHASE_SPLIT"
#endif
struct chase_w_t
{
    ap_uint<16> addr; // TB_PADDR(ck, a) of the logical strip ck (the owner XORs the slot bits with the batch mask)
    tb_word2_t w;
    bool last; // in-band end-of-fill marker (after every write of the batch)
};
#define CHASE_DQ_ARG
#define CHASE_DQ
#endif
#ifndef CHASE_GRANT
#define CHASE_GQ_ARG
#define CHASE_GQ
#endif
typedef hls::stream<chase_w_t> tb_sink_t;
#ifdef CHASE_COLWE
typedef tb_col_t chase_mem_t[TB_NCOL][TBMEM_SIZE / WF_C];
#else
typedef tb_mem_t chase_mem_t;
#endif
#elif TB_SCHEME != 0
typedef tb_mem_t tb_sink_t;
#endif

namespace TBMem
{
    /** One radix-3 term d * 3^K as a constant select (cannot be re-canonicalised into a DSP multiply). */
    template <int P3>
    inline ap_uint<8> R3Term(ap_uint<2> d)
    {
#pragma HLS inline
        return d == 1 ? (ap_uint<8>)P3 : d == 2 ? (ap_uint<8>)(2 * P3) : (ap_uint<8>)0;
    }

    /** Radix-3 encode five digits (each in {0,1,2}) into one byte: d0 + 3 d1 + 9 d2 + 27 d3 + 81 d4. */
    inline ap_uint<8> R3Encode5(ap_uint<2> d0, ap_uint<2> d1, ap_uint<2> d2, ap_uint<2> d3, ap_uint<2> d4)
    {
#pragma HLS inline
        return (ap_uint<8>)(R3Term<1>(d0) + R3Term<3>(d1) + R3Term<9>(d2) + R3Term<27>(d3) + R3Term<81>(d4));
    }

    /** Extract digit k (0..4) of a radix-3 byte, returned as tbp_t (digit + 1). LUT ROM, no arithmetic. */
    inline tbp_t R3Decode(ap_uint<8> b, ap_uint<3> k)
    {
#pragma HLS inline
        // Fully partitioned constant table = combinational LUT logic (a ROM's read register would sit on the
        // traceback loop's address recurrence and force II=2).
#pragma HLS array_partition variable = TB_R3_DEC_ROM type = complete
        const ap_uint<10> w = TB_R3_DEC_ROM[b];
        ap_uint<2> d;
        switch (k)
        {
        case 0: d = w.range(1, 0); break;
        case 1: d = w.range(3, 2); break;
        case 2: d = w.range(5, 4); break;
        case 3: d = w.range(7, 6); break;
        default: d = w.range(9, 8); break;
        }
        return (tbp_t)(d + 1);
    }

    /** Pointer -> digit (TB_LEFT=1 -> 0, TB_DIAG=2 -> 1, TB_UP=3 -> 2). */
    inline ap_uint<2> Digit(tbp_t t)
    {
#pragma HLS inline
        return (ap_uint<2>)(t - 1);
    }

#if TB_SCHEME != 0
    /** Pack one wavefront of PE pointers into a memory word. */
    inline tb_word_t Pack(const tbp_t (&tbp)[PE_NUM])
    {
#pragma HLS inline
        tb_word_t w = 0;
#if TB_SCHEME == 1
        for (int i = 0; i < PE_NUM; i++)
        {
#pragma HLS unroll
            w.range(2 * i + 1, 2 * i) = tbp[i];
        }
#else
        for (int g = 0; g < TB_R3_GROUPS; g++)
        {
#pragma HLS unroll
            ap_uint<2> d[5];
            for (int k = 0; k < 5; k++)
            {
#pragma HLS unroll
                d[k] = (5 * g + k < PE_NUM) ? Digit(tbp[5 * g + k]) : (ap_uint<2>)0;
            }
            w.range(8 * g + 7, 8 * g) = R3Encode5(d[0], d[1], d[2], d[3], d[4]);
        }
#endif
        return w;
    }

    /** Raw (unpacked) wavefront of pointers as 2*PE bits, PE p at [2p+1:2p] (TB_TRIM=1 head buffer). */
    typedef ap_uint<2 * PE_NUM> tb_raw_t;
    inline tb_raw_t Raw(const tbp_t (&tbp)[PE_NUM])
    {
#pragma HLS inline
        tb_raw_t r = 0;
        for (int i = 0; i < PE_NUM; i++)
        {
#pragma HLS unroll
            r.range(2 * i + 1, 2 * i) = tbp[i];
        }
        return r;
    }

#ifdef FAST_WF2
// Logical store-word address (col >> WF_SH) -> physical URAM word. Every FAST_WF2 store access (fill Write2/Write4,
// GetWord, the FAST_TBWIN reader) goes through this one mapping (a chasing store will alternate the strip -> slot mapping).
#ifndef TB_WADDR
#define TB_WADDR(a) (a)
#endif
#if defined(TB_TRIM) && TB_TRIM
// TB_TRIM: logical store word a of chunk ck (stride-L column coordinate, a = col >> WF_SH, col = ck * L + w) ->
// ck * (L / C) + (a mod (L / C)): the strip's tail words (w >= L) fold onto its head words. Pure wiring (L, C powers
// of two). Valid for any a (also below the strip: wraps inside it), so the TBWIN reader needs no clamp.
#define TB_WPS (MAX_REFERENCE_LENGTH / WF_C)
static_assert((MAX_REFERENCE_LENGTH & (MAX_REFERENCE_LENGTH - 1)) == 0, "TB_TRIM needs a power-of-two L");
static_assert((PE_NUM & (PE_NUM - 1)) == 0 && PE_NUM <= MAX_REFERENCE_LENGTH, "TB_TRIM needs a power-of-two PE_NUM <= L");
#define TB_PADDR(ck, a) (TB_WADDR(((ck) * TB_WPS) | ((a) & (TB_WPS - 1))))
#else
#define TB_PADDR(ck, a) (TB_WADDR(a))
#endif
    /** Store two packed wavefront words (columns col_even, col_even + 1) as one double word. */
    inline void Write2(tb_mem_t &m, int col_even, const tb_word_t &w0, const tb_word_t &w1)
    {
#pragma HLS inline
#if WF_C == 2
        m[TB_WADDR(col_even >> 1)] = (w1, w0);
#endif
    }
    /** FAST_WF4: store four packed wavefront words (columns 4a .. 4a + 3) at physical word `paddr`. */
    inline void Write4(tb_mem_t &m, int paddr, const tb_word_t &w0, const tb_word_t &w1, const tb_word_t &w2,
                       const tb_word_t &w3)
    {
#pragma HLS inline
#if WF_C == 4
        m[paddr] = (w3, w2, w1, w0);
#endif
    }
#ifdef FAST_CHASE
    inline void Write4(tb_sink_t &s CHASE_DQ_ARG, int paddr, const tb_word_t &w0, const tb_word_t &w1,
                       const tb_word_t &w2, const tb_word_t &w3)
    {
#pragma HLS inline
        chase_w_t x;
        x.addr = paddr;
#ifdef CHASE_SPLIT
#ifdef CHASE_WNB
        dq.write_nb((w3, w2, w1, w0)); // CHASE_GRANT: the owner drains every cycle, never full
#else
        dq.write((w3, w2, w1, w0));
#endif
#else
        x.w = (w3, w2, w1, w0);
#endif
        x.last = false;
#ifdef CHASE_WNB
        s.write_nb(x);
#else
        s.write(x);
#endif
    }
#endif
    /** WF4_C2 (notes/chase3_p256): store one WF_C-wavefront word (already concatenated) at physical word `paddr`. */
    inline void WriteW(tb_mem_t &m, int paddr, const tb_word2_t &d)
    {
#pragma HLS inline
        m[paddr] = d;
    }
#ifdef FAST_CHASE
#ifdef CHASE_COLWE
    inline void WriteW(tb_sink_t &s CHASE_DQ_ARG, int paddr, const tb_word2_t &d, const chase_en_t en)
#else
    inline void WriteW(tb_sink_t &s CHASE_DQ_ARG, int paddr, const tb_word2_t &d)
#endif
    {
#pragma HLS inline
        chase_w_t x;
        x.addr = paddr;
#ifdef CHASE_COLWE
        x.en = en;
#endif
#ifdef CHASE_SPLIT
#ifdef CHASE_WNB
        dq.write_nb(d);
#else
        dq.write(d);
#endif
#else
        x.w = d;
#endif
        x.last = false;
#ifdef CHASE_WNB
        s.write_nb(x);
#else
        s.write(x);
#endif
    }
#endif
#ifdef CHASE_COLWE
    /** CHASE_COLWE: write the enabled store columns of word w at address a (column bits clipped at the slot end). */
    inline void ColWrite(chase_mem_t &m, const ap_uint<16> a, const tb_word2_t &w, const chase_en_t en)
    {
#pragma HLS inline
        for (int sl = 0; sl < WF_C; sl++)
        {
#pragma HLS unroll
            for (int c = 0; c < TB_NCS; c++)
            {
#pragma HLS unroll
                const int lo = TB_WORD_BITS * sl + 8 * TB_CGRP * c;
                const int nb = (8 * TB_CGRP * (c + 1) <= TB_WORD_BITS) ? 8 * TB_CGRP : TB_WORD_BITS - 8 * TB_CGRP * c;
                if (en[sl * TB_NCS + c])
                    m[sl * TB_NCS + c][a] = (tb_col_t)w.range(lo + nb - 1, lo);
            }
        }
    }
    /** CHASE_COLWE: the store word at address a (all columns, padding bits dropped). */
    inline tb_word2_t ColRead(chase_mem_t &m, const ap_uint<16> a)
    {
#pragma HLS inline
        tb_word2_t w = 0;
        for (int sl = 0; sl < WF_C; sl++)
        {
#pragma HLS unroll
            for (int c = 0; c < TB_NCS; c++)
            {
#pragma HLS unroll
                const int lo = TB_WORD_BITS * sl + 8 * TB_CGRP * c;
                const int nb = (8 * TB_CGRP * (c + 1) <= TB_WORD_BITS) ? 8 * TB_CGRP : TB_WORD_BITS - 8 * TB_CGRP * c;
                const tb_col_t x = m[sl * TB_NCS + c][a];
                w.range(lo + nb - 1, lo) = x.range(nb - 1, 0);
            }
        }
        return w;
    }
#endif
    /** The packed wavefront word of physical column `col` (untrimmed store; the TBWIN reader does its own mapping). */
    inline tb_word_t GetWord(tb_mem_t &m, int col)
    {
#pragma HLS inline
        const tb_word2_t d = m[TB_WADDR(col >> WF_SH)];
        const int s = col & (WF_C - 1);
        return (tb_word_t)d.range((s + 1) * TB_WORD_BITS - 1, s * TB_WORD_BITS);
    }
#else
    inline tb_word_t GetWord(tb_mem_t &m, int col)
    {
#pragma HLS inline
        return m[col];
    }
#endif

    /** Store one packed wavefront word at physical column `col`. */
    inline void Write(tb_mem_t &m, int col, const tb_word_t &w)
    {
#pragma HLS inline
#ifndef TB_PORT_BITS
        m[col] = w;
#else
        const ap_uint<TB_NSUB * TB_PORT_BITS> wp = w;
        for (int s = 0; s < TB_NSUB; s++)
        {
#pragma HLS unroll
            m[col * TB_NSUB + s] = wp.range(TB_PORT_BITS * s + TB_PORT_BITS - 1, TB_PORT_BITS * s);
        }
#endif
    }

#ifdef TB_PORT_BITS
    /** Return the port sub-word holding bit `bitpos` of the logical word at `col`, and the bit offset in it. */
    inline tb_port_t ReadSub(tb_mem_t &m, int col, int bitpos, int &off)
    {
#pragma HLS inline
        int s = 0;
        for (int t = 1; t < TB_NSUB; t++)
        {
#pragma HLS unroll
            s += (bitpos >= t * TB_PORT_BITS) ? 1 : 0;
        }
        off = bitpos - s * TB_PORT_BITS;
        return m[col * TB_NSUB + s];
    }
#endif
#endif

    /** Read the pointer of PE `pe` at physical column `col`. */
    inline tbp_t Read(tb_mem_t &m, int pe, int col)
    {
#pragma HLS inline
#if TB_SCHEME == 0
        return m[pe][col];
#elif TB_SCHEME == 1
#ifndef TB_PORT_BITS
        tb_word_t w = GetWord(m, col);
        return (tbp_t)w.range(2 * pe + 1, 2 * pe);
#else
        int off;
        tb_port_t w = ReadSub(m, col, 2 * pe, off);
        return (tbp_t)w.range(off + 1, off);
#endif
#elif defined(TB_R3_DECODE_ALL) && TB_R3_DECODE_ALL && !defined(TB_PORT_BITS)
        // Decode-first: every PE position p has a constant (byte p/5, digit p%5), so its 2-bit digit is a fixed
        // 8-input function of the word; the variable `pe` then drives a plain PE:1 select of 2-bit values, the
        // same select `bin` has. Shortens the traceback recurrence (word -> pointer -> next address).
        tb_word_t w = GetWord(m, col);
#pragma HLS array_partition variable = TB_R3_DEC_ROM type = complete
        ap_uint<2> dig[PE_NUM];
#pragma HLS array_partition variable = dig type = complete
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            const ap_uint<10> t = TB_R3_DEC_ROM[(ap_uint<8>)w.range(8 * (p / 5) + 7, 8 * (p / 5))];
            dig[p] = t.range(2 * (p % 5) + 1, 2 * (p % 5));
        }
        return (tbp_t)(dig[pe] + 1);
#else
#ifndef TB_PORT_BITS
        tb_word_t w = GetWord(m, col);
#endif
        // pe -> (group, digit) through a constant table (avoids a runtime divide/multiply).
#pragma HLS array_partition variable = TB_R3_GRP_ROM type = complete
#pragma HLS array_partition variable = TB_R3_SUB_ROM type = complete
        const ap_uint<8> pe8 = pe;
        const ap_uint<7> g = TB_R3_GRP_ROM[pe8];
        const ap_uint<3> k = TB_R3_SUB_ROM[pe8];
#ifndef TB_PORT_BITS
        ap_uint<8> b = w.range(8 * g + 7, 8 * g);
#else
        int off;
        tb_port_t w = ReadSub(m, col, 8 * g, off);
        ap_uint<8> b = w.range(off + 7, off);
#endif
        return R3Decode(b, k);
#endif
    }
}

#endif // DP_HLS_TB_MEM_H
