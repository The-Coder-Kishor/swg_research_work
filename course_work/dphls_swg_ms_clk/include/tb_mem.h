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

#if defined(TB_RELOC) && TB_RELOC && TB_SCHEME == 0
#error "TB_RELOC needs a merged scheme (TB_SCHEME=1 bin or 2 r3)"
#endif
#if TB_SCHEME == 0
typedef tbp_t tb_mem_t[PE_NUM][TBMEM_SIZE];
#elif TB_SCHEME == 1 || TB_SCHEME == 2
#if defined(TB_RELOC) && TB_RELOC
#if TB_TBP_BITS != 4
#error "TB_RELOC (flag relocation) is implemented for affine (4-bit) pointers only"
#endif
#if TB_SCHEME == 1
// reloc bin: 8-code alphabet (lemma A only), 3 raw bits per cell
#define TB_WORD_BITS (3 * PE_NUM)
#else
// reloc r3: 6-code alphabet (lemmas A + B), one trit (26 r3 bytes at PE128) + one raw bit per cell
#define TB_RBIT_BASE (8 * TB_R3_GROUPS)
#define TB_FLAG_BASE (8 * TB_R3_GROUPS)  // stock Pack/Read still compile (unused)
#define TB_WORD_BITS (8 * TB_R3_GROUPS + PE_NUM)
#endif
#elif TB_SCHEME == 1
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
// [dphls_affine_lean3] TB_XBITS=n (split store, notes/affine_lean3/NOTES.md): the store word is kept in two arrays at
// the same address -- the low TB_WORD_BITS-n bits in the main array (URAM; chosen so its width is a multiple of the
// 72-b URAM column: PE256 r3+reloc 672 b = 648 + 24) and the top n bits in a sidecar array (BRAM). Pure bit slicing:
// the fill writes both halves of the same word, the traceback reader reads both and concatenates. Needs FAST_ATBWIN
// (the only reader converted), FAST_ADIFF + TB_RELOC (the only writer converted). TB_XBITS_MUT (mutation test only): the
// reader drops the sidecar bits (reads them as 0).
#ifdef TB_XBITS
#if TB_XBITS <= 0 || TB_XBITS >= TB_WORD_BITS
#error "TB_XBITS must be in (0, TB_WORD_BITS)"
#endif
#if !defined(FAST_ATBWIN) || !defined(FAST_ADIFF) || !(defined(TB_RELOC) && TB_RELOC)
#error "TB_XBITS needs FAST_ATBWIN, FAST_ADIFF and TB_RELOC (the only reader / writer converted)"
#endif
#define TB_MBITS (TB_WORD_BITS - TB_XBITS)
typedef ap_uint<TB_MBITS> tb_mword_t;
typedef ap_uint<TB_XBITS> tb_xword_t;
typedef tb_mword_t tb_mmem_t[TBMEM_SIZE];
#ifdef CLK_XBANK
// [dphls_swg_clk] CLK_XBANK: the sidecar is banked by address bits [15:12] into TB_XBANK_N arrays of 4096 words
// (PE128 L2048: 9 x 4096 x 24 b = 3 RAMB36 (4K x 9) per bank, no BRAM cascade). One 34,800-deep array was built as
// 8-deep RAMB36 cascades plus a LUT bank mux, so the read register q0_t1 sat after the mux and could not be packed
// into the BRAM (OOC clk_k3 worst class: chase_store_x cascade -> q0_t1, 8 levels, -0.832 @2.6 ns). Now each bank's
// output register is the BRAM's own and the 9:1 bank mux is in the reader's fabric logic. Same words, same addresses.
// CLK_XBANK_MUT (mutation test only): reads of the last (partial) bank go to the bank below.
#define TB_XBANK_LG 12
#define TB_XBANK_D (1 << TB_XBANK_LG)
#define TB_XBANK_N ((TBMEM_SIZE + TB_XBANK_D - 1) / TB_XBANK_D)
typedef tb_xword_t tb_xmem_t[TB_XBANK_N][TB_XBANK_D];
#else
typedef tb_xword_t tb_xmem_t[TBMEM_SIZE];
#endif
typedef tb_mmem_t tbm_main_t;
#define TBM_PARAM(n) tb_mmem_t &n, tb_xmem_t &n##_x
#define TBM_ARG(n) n, n##_x
#define TBM_READ(n, a) TBMem::Join(n[a], TBMem::XRead(n##_x, a))
#define TBM_WRITE(n, a, w) TBMem::Write2(n, n##_x, a, w)
#endif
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
#ifndef TB_XBITS
typedef tb_mem_t tbm_main_t;
#define TBM_PARAM(n) tb_mem_t &n
#define TBM_ARG(n) n
#define TBM_READ(n, a) ((tb_word_t)n[a])
#define TBM_WRITE(n, a, w) TBMem::Write(n, a, w)
#elif defined(TB_PORT_BITS) || TB_SCHEME == 0
#error "TB_XBITS needs TB_SCHEME 1 or 2 without TB_PORT_BITS"
#endif

// [dphls_swg_chase] FAST_ACHASE (notes/swg_chase/NOTES.md): the fill does not own the store; it sends every store
// word to the block's store owner (tb_awin.h TbAOwner) through a write queue. addr = PHYSICAL word index (slot-mapped
// by the fill), ck = logical strip (csim interlock model only), last = end-of-fill marker (no data).
#ifdef FAST_ACHASE
#include <hls_stream.h>
struct ach_w_t
{
    ap_uint<16> addr;
    ap_uint<6> ck;
    bool last;
    tb_word_t w;
};
typedef hls::stream<ach_w_t> ach_wq_t;
#define TBF_PARAM(n) ach_wq_t &n
#define ACH_CKM (CK_NUM - 1)
#define ACH_WPS (MAX_REFERENCE_LENGTH + PE_NUM - 1) // words per strip slot (= the logical strip stride)
#else
#define TBF_PARAM(n) TBM_PARAM(n)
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

#ifdef TB_XBITS
    /** Split store: write the low TB_MBITS bits to the main array and the top TB_XBITS bits to the sidecar. */
    inline void Write2(tb_mmem_t &m, tb_xmem_t &x, int col, const tb_word_t &w)
    {
#pragma HLS inline
        m[col] = (tb_mword_t)w.range(TB_MBITS - 1, 0);
#ifdef CLK_XBANK
        x[col >> TB_XBANK_LG][col & (TB_XBANK_D - 1)] = (tb_xword_t)w.range(TB_WORD_BITS - 1, TB_MBITS);
#else
        x[col] = (tb_xword_t)w.range(TB_WORD_BITS - 1, TB_MBITS);
#endif
    }
    /** Split store: sidecar word at address a (CLK_XBANK: bank a[15:12], offset a[11:0]). */
    inline tb_xword_t XRead(const tb_xmem_t &x, int a)
    {
#pragma HLS inline
#ifdef CLK_XBANK
        int b = a >> TB_XBANK_LG;
#ifdef CLK_XBANK_MUT
        if (b == TB_XBANK_N - 1)
            b = TB_XBANK_N - 2;  // mutation test only: the last bank's reads go to the bank below
#endif
        return x[b][a & (TB_XBANK_D - 1)];
#else
        return x[a];
#endif
    }
    /** Split store: the stored word = {sidecar, main}. */
    inline tb_word_t Join(const tb_mword_t &m, const tb_xword_t &x)
    {
#pragma HLS inline
        tb_word_t w;
        w.range(TB_MBITS - 1, 0) = m;
#ifdef TB_XBITS_MUT
        (void)x;
        w.range(TB_WORD_BITS - 1, TB_MBITS) = 0; // mutation test only: sidecar bits lost
#else
        w.range(TB_WORD_BITS - 1, TB_MBITS) = x;
#endif
        return w;
    }
#endif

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

#if defined(TB_RELOC) && TB_RELOC
    /*
     * Flag relocation (notes/review/IMPROVEMENTS_ENC.md §1, notes/reloc/RESULTS.md).
     * Cell c = (i,j) stores its H source dir(c) plus the RELOCATED flags
     *   nI(c) = I-extend flag of (i, j+1)  (stock bit 2 of the right neighbour),
     *   nD(c) = D-extend flag of (i+1, j)  (stock bit 3 of the lower neighbour).
     * The traceback reads the flag from the cell it moves INTO (pending states INSQ/DELQ, kernel StateMapping).
     * Lemma A (ext <= 0, matrix level): dir LEFT => nI = ext; dir UP => nD = ext.            -> 8 codes (bin, 3 b)
     * Lemma B (mismatch > 2*open, path level): the trace never needs nI at an UP cell or nD at a LEFT cell to say
     *   "open"; gap cells carry no flag.                                                   -> 6 codes (r3, trit+bit)
     * Returned pointer uses the stock bit layout: [1:0] dir, bit 2 = nI (1 = extend), bit 3 = nD (1 = extend).
     */
    inline tb_word_t PackReloc(const tbp_t (&dir)[PE_NUM], const bool (&ni)[PE_NUM], const bool (&nd)[PE_NUM])
    {
#pragma HLS inline
        tb_word_t w = 0;
#if TB_SCHEME == 1
        // 8 codes in 3 bits: c2 = DIAG; DIAG: c1 = nI, c0 = nD; LEFT: c1 = 0, c0 = nD; UP: c1 = 1, c0 = nI.
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            const ap_uint<2> h = dir[p].range(1, 0);
            const bool dg = (h == 2), up = (h == 3);
            ap_uint<3> c;
            c[2] = dg;
            c[1] = dg ? ni[p] : up;
            c[0] = dg ? nd[p] : (up ? ni[p] : nd[p]);
            w.range(3 * p + 2, 3 * p) = c;
        }
#else
        // 6 codes as (trit t, bit b): t = 0 gap cell (b = 0 LEFT, 1 UP); t = 1 DIAG nI open; t = 2 DIAG nI ext;
        // for DIAG, b = nD.
        for (int g = 0; g < TB_R3_GROUPS; g++)
        {
#pragma HLS unroll
            ap_uint<2> d[5];
            for (int k = 0; k < 5; k++)
            {
#pragma HLS unroll
                const int p = 5 * g + k;
                if (p < PE_NUM)
                {
                    const bool dg = (dir[p].range(1, 0) == 2);
                    d[k] = dg ? (ni[p] ? (ap_uint<2>)2 : (ap_uint<2>)1) : (ap_uint<2>)0;
                }
                else
                    d[k] = 0;
            }
            w.range(8 * g + 7, 8 * g) = R3Encode5(d[0], d[1], d[2], d[3], d[4]);
        }
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            const ap_uint<2> h = dir[p].range(1, 0);
            w[TB_RBIT_BASE + p] = (h == 2) ? nd[p] : (h == 3);
        }
#endif
        return w;
    }

    // [dphls_swg_fast] cell decoders of the relocated store, shared by ReadReloc and the FAST_ATBWIN reader (tb_awin.h)
    // so the TB_RELOC_MUT hooks apply to both. Returned pointer: [1:0] dir, bit 2 = nI, bit 3 = nD (1 = extend).
#if TB_SCHEME == 1
    /** bin 8-code cell c (3 bits) -> pointer. */
    inline tbp_t RelocBinCell(const ap_uint<3> c)
    {
#pragma HLS inline
        ap_uint<2> h;
        bool ni, nd;
        h = c[2] ? (ap_uint<2>)2 : (c[1] ? (ap_uint<2>)3 : (ap_uint<2>)1);
        ni = c[2] ? (bool)c[1] : (c[1] ? (bool)c[0] : true);   // LEFT: nI = ext by lemma A
        nd = c[2] ? (bool)c[0] : (c[1] ? true : (bool)c[0]);   // UP: nD = ext by lemma A
#if defined(TB_RELOC_MUT) && TB_RELOC_MUT == 4
        if (!c[2] && !c[1]) ni = false;                         // mutation: break lemma A at LEFT cells
#endif
#if defined(TB_RELOC_MUT) && TB_RELOC_MUT == 2
        if (h == 2) { const bool x = ni; ni = nd; nd = x; }      // mutation: swap the DIAG flags
#endif
        tbp_t r = h;
        r[2] = ni;
        r[3] = nd;
        return r;
    }
#else
    /** r3 6-code cell (trit t in {0,1,2}, raw bit b) -> pointer. */
    inline tbp_t RelocR3Cell(const ap_uint<2> t, const bool b)
    {
#pragma HLS inline
        ap_uint<2> h;
        bool ni, nd;
        h = (t != 0) ? (ap_uint<2>)2 : (b ? (ap_uint<2>)3 : (ap_uint<2>)1);
        ni = (t != 1);              // gap cells: ext (LEFT: lemma A; UP: lemma B never reads "open"); DIAG: t
        nd = (t == 0) ? true : b;   // gap cells: ext (UP: lemma A; LEFT: lemma B); DIAG: b
#if defined(TB_RELOC_MUT) && TB_RELOC_MUT == 4
        if (t == 0 && !b) ni = false;                           // mutation: break lemma A at LEFT cells
#endif
#if defined(TB_RELOC_MUT) && TB_RELOC_MUT == 2
        if (h == 2) { const bool x = ni; ni = nd; nd = x; }      // mutation: swap the DIAG flags
#endif
        tbp_t r = h;
        r[2] = ni;
        r[3] = nd;
        return r;
    }
#endif

    inline tbp_t ReadReloc(tb_mem_t &m, int pe, int col)
    {
#pragma HLS inline
        tb_word_t w = m[col];
#if TB_SCHEME == 1
        const ap_uint<3> c = w.range(3 * pe + 2, 3 * pe);
        return RelocBinCell(c);
#else
#pragma HLS array_partition variable = TB_R3_GRP_ROM type = complete
#pragma HLS array_partition variable = TB_R3_SUB_ROM type = complete
        const ap_uint<8> pe8 = pe;
        const ap_uint<7> g = TB_R3_GRP_ROM[pe8];
        const ap_uint<3> k = TB_R3_SUB_ROM[pe8];
        const ap_uint<8> b8 = w.range(8 * g + 7, 8 * g);
        const ap_uint<2> t = (ap_uint<2>)(R3Decode(b8, k) - 1);
        const bool b = w[TB_RBIT_BASE + pe];
        return RelocR3Cell(t, b);
#endif
    }
#endif
}

#endif // DP_HLS_TB_MEM_H
