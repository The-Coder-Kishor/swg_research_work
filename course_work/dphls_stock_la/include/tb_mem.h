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
 *
 * Affine (Gotoh) pointers, TB_TBP_BITS == 4 (dphls_affine/kernels/global_affine/params.h): tbp_t is 4 bits,
 * bits[1:0] = H source (1 LEFT, 2 DIAG, 3 UP; 0 never produced), bit 2 = I-extend flag, bit 3 = D-extend flag
 * (12 live states).
 *   scheme 1 (bin): ap_uint<4*PE>, cell p at bits [4p+3:4p] (4 b/cell).
 *   scheme 2 (r3 separable): ap_uint<8*G + 2*PE>, G = ceil(PE/5). Layout [r3 bytes | raw flag bits]:
 *       bits [8G-1:0]          : H-source trits, byte g = PEs 5g..5g+4, exactly the linear r3 encoder/decoder,
 *                                fed with tbp[1:0] (digit = tbp[1:0] - 1);
 *       bits [8G+2p+1 : 8G+2p] : tbp[3:2] of PE p, stored raw (no decode).
 *     3.6 b/cell + group padding.
 */
#ifndef DP_HLS_TB_MEM_H
#define DP_HLS_TB_MEM_H

#include <ap_int.h>
#ifndef __SYNTHESIS__
#include <cstdio>
#include <cstdlib>
#endif
#include "dp_hls_common.h"
#include "tb_r3_tables.h"

#ifndef TB_SCHEME
#define TB_SCHEME 0
#endif
#ifndef TB_IMPL
#define TB_IMPL 0
#endif

#define TB_R3_GROUPS ((PE_NUM + 4) / 5)
#ifndef TB_TBP_BITS
#define TB_TBP_BITS 2
#endif
#if TB_TBP_BITS != 2 && TB_TBP_BITS != 4
#error "TB_TBP_BITS must be 2 (linear) or 4 (affine)"
#endif

#if TB_SCHEME == 0
typedef tbp_t tb_mem_t[PE_NUM][TBMEM_SIZE];
#elif TB_SCHEME == 1 || TB_SCHEME == 2
#if TB_SCHEME == 1
#define TB_WORD_BITS (TB_TBP_BITS * PE_NUM)
#elif TB_TBP_BITS == 2
#define TB_WORD_BITS (8 * TB_R3_GROUPS)
#else
#define TB_FLAG_BASE (8 * TB_R3_GROUPS)
#define TB_WORD_BITS (8 * TB_R3_GROUPS + 2 * PE_NUM)
#endif
typedef ap_uint<TB_WORD_BITS> tb_word_t;
#ifndef TB_PORT_BITS
typedef tb_word_t tb_mem_t[TBMEM_SIZE];
#else
#if TB_TBP_BITS != 2
#error "TB_PORT_BITS (E6 shared port) is only implemented for 2-bit (linear) pointers"
#endif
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

    /** Pointer -> digit (TB_LEFT=1 -> 0, TB_DIAG=2 -> 1, TB_UP=3 -> 2). Only the H-source bits [1:0] are used,
     *  so affine flag bits (tbp[3:2]) never leak into the trit. */
    inline ap_uint<2> Digit(tbp_t t)
    {
#pragma HLS inline
        const ap_uint<2> h = t.range(1, 0);
        return (ap_uint<2>)(h - 1);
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
            w.range(TB_TBP_BITS * i + TB_TBP_BITS - 1, TB_TBP_BITS * i) = tbp[i];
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
#if defined(TB_ASSERT_NO_PH) && !defined(__SYNTHESIS__)
                // dphls_local_affine_fast csim guard: r3 has no code for H-source 0 (TB_PH / TB_END). Stock local
                // affine never writes it (its PH branch is dead code); abort if that ever stops being true.
                if (5 * g + k < PE_NUM && tbp[5 * g + k].range(1, 0) == 0) { fprintf(stderr, "TB_ASSERT_NO_PH: H-source 0 written\n"); abort(); }
#endif
            }
            w.range(8 * g + 7, 8 * g) = R3Encode5(d[0], d[1], d[2], d[3], d[4]);
        }
#if TB_TBP_BITS == 4
        // Affine: E/F (I/D extend) flags stored raw after the trit bytes.
        for (int i = 0; i < PE_NUM; i++)
        {
#pragma HLS unroll
            w.range(TB_FLAG_BASE + 2 * i + 1, TB_FLAG_BASE + 2 * i) = tbp[i].range(3, 2);
        }
#endif
#endif
        return w;
    }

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
        tb_word_t w = m[col];
        return (tbp_t)w.range(TB_TBP_BITS * pe + TB_TBP_BITS - 1, TB_TBP_BITS * pe);
#else
        int off;
        tb_port_t w = ReadSub(m, col, 2 * pe, off);
        return (tbp_t)w.range(off + 1, off);
#endif
#elif defined(TB_R3_DECODE_ALL) && TB_R3_DECODE_ALL && !defined(TB_PORT_BITS)
        // Decode-first: every PE position p has a constant (byte p/5, digit p%5), so its 2-bit digit is a fixed
        // 8-input function of the word; the variable `pe` then drives a plain PE:1 select of 2-bit values, the
        // same select `bin` has. Shortens the traceback recurrence (word -> pointer -> next address).
        tb_word_t w = m[col];
#pragma HLS array_partition variable = TB_R3_DEC_ROM type = complete
        ap_uint<2> dig[PE_NUM];
#pragma HLS array_partition variable = dig type = complete
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            const ap_uint<10> t = TB_R3_DEC_ROM[(ap_uint<8>)w.range(8 * (p / 5) + 7, 8 * (p / 5))];
            dig[p] = t.range(2 * (p % 5) + 1, 2 * (p % 5));
        }
#if TB_TBP_BITS == 4
        const ap_uint<2> fl = w.range(TB_FLAG_BASE + 2 * pe + 1, TB_FLAG_BASE + 2 * pe);
        return (tbp_t)(((ap_uint<4>)fl << 2) | (ap_uint<4>)(dig[pe] + 1));
#else
        return (tbp_t)(dig[pe] + 1);
#endif
#else
#ifndef TB_PORT_BITS
        tb_word_t w = m[col];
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
#if TB_TBP_BITS == 4
        // H source through the unchanged r3 decoder; the two flag bits are a plain 2-bit select (no decode).
        const ap_uint<2> fl = w.range(TB_FLAG_BASE + 2 * pe + 1, TB_FLAG_BASE + 2 * pe);
        const ap_uint<2> h = R3Decode(b, k);
        return (tbp_t)(((ap_uint<4>)fl << 2) | (ap_uint<4>)h);
#else
        return R3Decode(b, k);
#endif
#endif
    }
}

#endif // DP_HLS_TB_MEM_H
