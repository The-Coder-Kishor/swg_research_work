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
// FAST_WF2: two wavefronts per store word (low half = even column, high half = odd column), half the depth.
typedef ap_uint<2 * TB_WORD_BITS> tb_word2_t;
typedef tb_word2_t tb_mem_t[TBMEM_SIZE / 2];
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

#ifdef FAST_WF2
// Logical store-word address (col >> 1) -> physical URAM word. Every FAST_WF2 store access (fill Write2, GetWord,
// the FAST_TBWIN reader) goes through this one mapping (a chasing store will alternate the strip -> slot mapping).
#ifndef TB_WADDR
#define TB_WADDR(a) (a)
#endif
    /** Store two packed wavefront words (columns col_even, col_even + 1) as one double word. */
    inline void Write2(tb_mem_t &m, int col_even, const tb_word_t &w0, const tb_word_t &w1)
    {
#pragma HLS inline
        m[TB_WADDR(col_even >> 1)] = (w1, w0);
    }
    /** The packed wavefront word of physical column `col`. */
    inline tb_word_t GetWord(tb_mem_t &m, int col)
    {
#pragma HLS inline
        const tb_word2_t d = m[TB_WADDR(col >> 1)];
        return (col & 1) ? (tb_word_t)d.range(2 * TB_WORD_BITS - 1, TB_WORD_BITS) : (tb_word_t)d.range(TB_WORD_BITS - 1, 0);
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
