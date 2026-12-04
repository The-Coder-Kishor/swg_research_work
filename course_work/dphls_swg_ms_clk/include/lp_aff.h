/**
 * @file lp_aff.h
 * @brief Liveness-pruned traceback store with an explicit presence bitmap ("LP-Bp") for DP-HLS global affine.
 *        Compiled only with -DTB_LP=1 (requires the r3-separable layout, -DTB_SCHEME=2, TB_TBP_BITS 4); without the
 *        flag this header is empty and the tree is the unmodified dphls_affine kernel.
 *
 * Bit-exact reference model: scripts_compression/lp_model.py (encode_bp / trace_bp, kind "affine").
 *
 * Why it is exact. A global traceback enters a non-last chunk c (PE query rows) only through its bottom row, in FSM
 * state MM or DEL, and then moves only up/left inside the chunk. So a pointer field can be read only if (cell, state)
 * is reachable backwards from a bottom-row (cell, MM|DEL):
 *     nM(w) = v & (F | (nI(w+1) & ~Iext(w+1)) | ((nD(w+1) & ~Dext(w+1)) >> 1) | ((nM(w+2) & isDIAG(w+2)) >> 1))
 *     nI(w) = v & ((nM(w) & isLEFT(w)) | (nI(w+1) & Iext(w+1)))
 *     nD(w) = v & (F | (nM(w) & isUP(w)) | ((nD(w+1) & Dext(w+1)) >> 1))
 * (word w of a chunk = wavefront w, slot p = cell (row p, col w-p); F = bottom slot; ">> 1" = slot p+1 -> p;
 * v = valid cells, 0 <= w-p < R). Fields outside nM/nI/nD are never dereferenced by the traceback FSM, so dropping
 * them is exact for every input and scoring (scripts_compression/cmpcore.live_affine; checked there on every path).
 *
 * Store (per block, PE128 L2048 numbers):
 *  - staging: the fill writes r3-separable words (TBMem::Pack, unchanged) into one chunk buffer lp_stage[NWMAX]
 *    whose address order flips every chunk (see LP_SADDR; -DLP_STAGE_DB=1 for a double buffer). The last chunk (it holds the start cell) is never encoded: the traceback reads it from staging.
 *  - encoder: while chunk c is filled, chunk c-1 is read back descending (one word per wavefront, inside the same
 *    II=1 loop) and for each word the presence bitmap of its 5-slot H-source r3 bytes (26), 8-slot I-flag bytes (16)
 *    and 8-slot D-flag bytes (16) that hold a live field is computed (58 bits). The present bytes, in that order,
 *    are appended to the byte stream Z (LP_LB-byte lines); the presence word plus the record's start position
 *    (line delta from the last checkpoint, 6 b; byte in line, 6 b) goes to lp_pres; every LP_G words the Z line index
 *    goes to lp_ckpt.
 *  - reader (inside the traceback loop): on entering chunk c at word w_e it fetches presence entry + checkpoint
 *    (1 cycle), then expands one word per cycle (descending) from two consecutive Z lines into a full r3-separable
 *    word (absent bytes = 0, never read) and shifts it into an LP_WIN-word window. The traceback FSM (unchanged
 *    StateMapping, unchanged r3 decode) reads the window, or the staging buffer in the last chunk. The reader's
 *    decisions use only the traceback position from the previous iteration, so no reader logic is in the
 *    pointer -> next-address recurrence beyond the window select.
 *  - overflow: Z has a fixed budget of LP_ZLINES lines. If a tile needs more, the encoder drops the excess and sets a
 *    sticky flag; the block then skips the traceback and returns tb_i = tb_j = -1 with an empty stream (AL_END). The
 *    host recomputes such pairs on its fallback path (CPU Gotoh with the kernel's tie rules = tools/affine_ref.py, or
 *    a non-LP CU). No other output changes.
 */
#ifndef DP_HLS_LP_AFF_H
#define DP_HLS_LP_AFF_H

#if defined(TB_LP) && TB_LP

#include <ap_int.h>
#include "dp_hls_common.h"
#include "tb_mem.h"
#include "frontend.h"
#ifndef __SYNTHESIS__
#include <cstdio>
#include <cstdlib>
#include <vector>
#endif

#if TB_SCHEME != 2 || TB_TBP_BITS != 4
#error "TB_LP requires the affine r3-separable layout: TB_SCHEME=2 and a 4-bit tbp_t (kernels/global_affine)"
#endif
#ifdef TB_PORT_BITS
#error "TB_LP does not support TB_PORT_BITS"
#endif
#ifdef BANDED
#error "TB_LP: global (rectangular) kernels only"
#endif

#define LP_NG5 TB_R3_GROUPS                 // H-source r3 bytes per word
#define LP_NG8 ((PE_NUM + 7) / 8)           // I-flag (and D-flag) bytes per word
#define LP_NP (LP_NG5 + 2 * LP_NG8)         // presence bits per word (58 at PE128)
#define LP_NWMAX (MAX_REFERENCE_LENGTH + PE_NUM - 1)
#define LP_NENC (CK_NUM > 1 ? CK_NUM - 1 : 1) // chunks that can be encoded (all but the last)
#ifndef LP_LB
#define LP_LB 63                            // Z line = 63 bytes = 504 b = 7 URAM columns
#endif
#define LP_LW (8 * LP_LB)
#ifndef LP_ZLINES
#define LP_ZLINES 8192                      // Z budget: 8192 x 504 b = 14 URAM (0.99 b per non-last-chunk cell at L2048)
#endif
#ifndef LP_G
#define LP_G 64                             // checkpoint spacing (words)
#endif
#define LP_NCKPT ((LP_NWMAX + LP_G - 1) / LP_G)
#ifndef LP_WIN
#define LP_WIN 3                            // reader -> traceback window (words)
#endif
#define LP_ACCW (LP_LW + 8 * LP_NP)         // encoder line accumulator
// Staging. Default: ONE chunk buffer (NWMAX words). Chunk c is stored ascending (address w) or descending (address
// NWMAX-1-w) by flip(c) = (last - c) & 1, so the last chunk is always ascending (the traceback address is the word
// index, as in the stock kernel). While chunk c is written at w = i, the encoder reads chunk c-1 at word nw-1-i: with
// opposite flips both touch the same address only in the same iteration (read in an earlier pipeline stage than the
// write), and every address written at step i was already read at a step <= i, so no unread word is overwritten.
// -DLP_STAGE_DB=1: double buffer (2 x NWMAX, half = flip(c)).
#if defined(LP_STAGE_DB) && LP_STAGE_DB
#define LP_SDEPTH (2 * LP_NWMAX)
#define LP_SADDR(f, w) ((f) * LP_NWMAX + (w))
#else
#define LP_SDEPTH (LP_NWMAX)
#define LP_SADDR(f, w) ((f) ? (LP_NWMAX - 1 - (w)) : (w))
#endif

static_assert(LP_LB >= LP_NP, "a word's record (<= LP_NP bytes) must fit in one Z line");
static_assert(LP_NP <= 60, "presence entry = LP_NP presence bits + 6-bit line delta + 6-bit byte-in-line <= 72 b");
static_assert(LP_NP <= 64, "compaction network has 6 stages");
static_assert(LP_LB <= 64, "byte-in-line field is 6 bits");
static_assert((LP_G * LP_NP + LP_LB) / LP_LB + 1 < 64, "line-delta field is 6 bits");
static_assert((LP_ZLINES & (LP_ZLINES - 1)) == 0 && LP_ZLINES <= 65536, "LP_ZLINES: power of 2, <= 65536");
static_assert((LP_G & (LP_G - 1)) == 0, "LP_G must be a power of 2");
static_assert(LP_WIN >= 3 && LP_WIN <= 8, "LP_WIN in 3..8");

typedef ap_uint<PE_NUM> lp_mask_t;
typedef ap_uint<72> lp_pres_t;
typedef ap_uint<LP_LW> lp_line_t;
typedef ap_uint<17> lp_ckpt_t;

namespace LPAff
{
#ifndef __SYNTHESIS__
    /** C-simulation-only statistics of the last AlignStatic call(s), read by the LP testbench. */
    struct Rec
    {
        long zbits;      // bits appended to Z (presence excluded)
        long zlines;     // Z lines used (incl. the partial last line)
        long pres_words; // presence entries written (encoded words)
        long tb_iters;   // traceback loop iterations (= cycles at II=1)
        long tb_steps;   // traceback steps (stream symbols)
        long restarts;   // reader restarts (chunk entries)
        int ovf;         // Z overflow -> pair returned for host recompute
    };
    inline std::vector<Rec> &Stats()
    {
        static std::vector<Rec> s;
        return s;
    }
    inline FILE *DumpFile()
    {
        static FILE *f = nullptr;
        static bool init = false;
        if (!init)
        {
            init = true;
            const char *p = getenv("LP_DUMP_PRES");
            if (p) f = fopen(p, "w");
        }
        return f;
    }
#endif

    struct EncState
    {
        lp_mask_t cM, cI, cD, dgc, dgn, vlo, vhi;
        ap_uint<LP_ACCW> acc;
        ap_uint<10> lvl; // valid bits in acc, < LP_LW between words
        ap_uint<20> zl;  // Z lines emitted so far (may pass LP_ZLINES: overflow)
        ap_uint<20> ckl; // Z line at the current checkpoint
        bool ovf;
    };

    inline void EncInit(EncState &e)
    {
        e.cM = 0; e.cI = 0; e.cD = 0; e.dgc = 0; e.dgn = 0; e.vlo = 0; e.vhi = 0;
        e.acc = 0; e.lvl = 0; e.zl = 0; e.ckl = 0; e.ovf = false;
    }

    /** One encoder step: word w (encode index k = nw-1-w) of chunk `ec`, read back from staging.
     *  pbase = ec * LP_NWMAX, cbase = ec * LP_NCKPT (constant per chunk). */
    inline void EncStep(const tb_word_t &word, int k, int w, int pbase, int cbase, EncState &e,
                        lp_pres_t (&pres)[LP_NENC * LP_NWMAX], lp_ckpt_t (&ckpt)[LP_NENC * LP_NCKPT],
                        lp_line_t (&z)[LP_ZLINES])
    {
#pragma HLS inline
        const bool first = (k == 0);
        lp_mask_t ALL = 0;
        ALL = ~ALL;
        lp_mask_t F = 0;
        F[PE_NUM - 1] = 1;
        const lp_mask_t cM = first ? (lp_mask_t)0 : e.cM;
        const lp_mask_t cI = first ? (lp_mask_t)0 : e.cI;
        const lp_mask_t cD = first ? (lp_mask_t)0 : e.cD;
        const lp_mask_t dgc = first ? (lp_mask_t)0 : e.dgc;
        const lp_mask_t dgn = first ? (lp_mask_t)0 : e.dgn;
        const lp_mask_t vlo = first ? ALL : e.vlo; // slots p <= w
        const lp_mask_t vhi = first ? F : e.vhi;   // slots p >= w-R+1 (word nw-1 holds only the bottom slot)
        const lp_mask_t v = vlo & vhi;

        // decode the staged r3-separable word (same tables as the traceback decoder)
#pragma HLS array_partition variable = TB_R3_DEC_ROM type = complete
        lp_mask_t isL = 0, isU = 0, isD = 0, ie = 0, de = 0;
        for (int g = 0; g < LP_NG5; g++)
        {
#pragma HLS unroll
            const ap_uint<10> t = TB_R3_DEC_ROM[(ap_uint<8>)word.range(8 * g + 7, 8 * g)];
            for (int j = 0; j < 5; j++)
            {
#pragma HLS unroll
                const int p = 5 * g + j;
                if (p < PE_NUM)
                {
                    const ap_uint<2> d = t.range(2 * j + 1, 2 * j);
                    isL[p] = (d == 0);
                    isD[p] = (d == 1);
                    isU[p] = (d == 2);
                }
            }
        }
        for (int p = 0; p < PE_NUM; p++)
        {
#pragma HLS unroll
            ie[p] = word[TB_FLAG_BASE + 2 * p];
            de[p] = word[TB_FLAG_BASE + 2 * p + 1];
        }

        // liveness of the three fields (MM: H source, INS: I flag, DEL: D flag)
#if defined(LP_FORCE_LIVE) && LP_FORCE_LIVE
        // TEST ONLY: every valid field live -> maximum-size records (datapath stress).
        const lp_mask_t nM = v, nI = v, nD = v;
#else
        const lp_mask_t nM = v & (F | cM | dgc);
        const lp_mask_t nI = v & ((nM & isL) | cI);
        const lp_mask_t nD = v & (F | (nM & isU) | cD);
#endif
        e.cM = (nI & ~ie) | ((nD & ~de) >> 1);
        e.cI = nI & ie;
        e.cD = (nD & de) >> 1;
        e.dgc = dgn;
        e.dgn = (nM & isD) >> 1;
        e.vlo = (w <= PE_NUM - 1) ? (lp_mask_t)(vlo >> 1) : vlo;
        e.vhi = vhi | (vhi >> 1);

        // presence bitmap and candidate bytes: [H r3 bytes | I-flag bytes | D-flag bytes]
        ap_uint<LP_NP> pr = 0;
        ap_uint<8> dd[LP_NP];
        bool vv[LP_NP];
        ap_uint<6> zz[LP_NP];
#pragma HLS array_partition variable = dd type = complete
#pragma HLS array_partition variable = vv type = complete
#pragma HLS array_partition variable = zz type = complete
        for (int g = 0; g < LP_NG5; g++)
        {
#pragma HLS unroll
            bool a = false;
            for (int j = 0; j < 5; j++)
            {
#pragma HLS unroll
                if (5 * g + j < PE_NUM) a = a || nM[5 * g + j];
            }
            pr[g] = a;
            dd[g] = word.range(8 * g + 7, 8 * g);
        }
        for (int g = 0; g < LP_NG8; g++)
        {
#pragma HLS unroll
            bool ai = false, ad = false;
            ap_uint<8> bi = 0, bd = 0;
            for (int j = 0; j < 8; j++)
            {
#pragma HLS unroll
                const int p = 8 * g + j;
                if (p < PE_NUM)
                {
                    ai = ai || nI[p];
                    ad = ad || nD[p];
                    bi[j] = ie[p];
                    bd[j] = de[p];
                }
            }
            pr[LP_NG5 + g] = ai;
            pr[LP_NG5 + LP_NG8 + g] = ad;
            dd[LP_NG5 + g] = bi;
            dd[LP_NG5 + LP_NG8 + g] = bd;
        }
        // compaction: present byte g moves down by the number of absent bytes below it (LSB-first log shifter)
        ap_uint<7> cnt = 0;
        {
            ap_uint<6> nz = 0;
            for (int g = 0; g < LP_NP; g++)
            {
#pragma HLS unroll
                vv[g] = pr[g];
                zz[g] = nz;
                nz += !pr[g];
                cnt += pr[g];
            }
        }
        for (int s = 0; s < 6; s++)
        {
#pragma HLS unroll
            bool v2[LP_NP];
            ap_uint<8> d2[LP_NP];
            ap_uint<6> z2[LP_NP];
#pragma HLS array_partition variable = v2 type = complete
#pragma HLS array_partition variable = d2 type = complete
#pragma HLS array_partition variable = z2 type = complete
            for (int i = 0; i < LP_NP; i++)
            {
#pragma HLS unroll
                const int src = i + (1 << s);
                const int sc = src < LP_NP ? src : 0;
                const bool stay = vv[i] && !zz[i][s];
                const bool come = (src < LP_NP) && vv[sc] && zz[sc][s];
                v2[i] = stay || come;
                d2[i] = come ? dd[sc] : dd[i];
                z2[i] = come ? zz[sc] : zz[i];
            }
            for (int i = 0; i < LP_NP; i++)
            {
#pragma HLS unroll
                vv[i] = v2[i];
                dd[i] = d2[i];
                zz[i] = z2[i];
            }
        }
        ap_uint<8 * LP_NP> rec = 0;
        for (int i = 0; i < LP_NP; i++)
        {
#pragma HLS unroll
            rec.range(8 * i + 7, 8 * i) = vv[i] ? dd[i] : (ap_uint<8>)0;
        }

        // presence entry with the record's start position; checkpoint every LP_G words
        const bool ck = (k % LP_G) == 0;
        const ap_uint<20> ckl = ck ? e.zl : e.ckl;
        e.ckl = ckl;
        if (ck) ckpt[cbase + k / LP_G] = (lp_ckpt_t)e.zl;
        lp_pres_t pe = 0;
        pe.range(LP_NP - 1, 0) = pr;
        pe.range(LP_NP + 5, LP_NP) = (ap_uint<6>)(e.zl - ckl);
        pe.range(LP_NP + 11, LP_NP + 6) = (ap_uint<6>)(e.lvl >> 3);
        pres[pbase + k] = pe;

        // append to the line accumulator; at most one full line per word
        ap_uint<LP_ACCW> acc = e.acc | ((ap_uint<LP_ACCW>)rec << e.lvl);
        ap_uint<10> lvl = e.lvl + 8 * cnt;
        if (lvl >= LP_LW)
        {
            if (e.zl < LP_ZLINES)
                z[e.zl.range(15, 0)] = acc.range(LP_LW - 1, 0);
            else
                e.ovf = true;
            acc >>= LP_LW;
            lvl -= LP_LW;
            e.zl++;
        }
        e.acc = acc;
        e.lvl = lvl;
#ifndef __SYNTHESIS__
        if (FILE *f = DumpFile())
        {
            fprintf(f, "%d %d %d", (int)Stats().size(), pbase / LP_NWMAX, k);
            for (int g = 0; g < LP_NP; g++) fputc(pr[g] ? '1' : '0', f);
            fputc('\n', f);
        }
#endif
    }

    /** Write the partial last line after the last encoded chunk. */
    inline void EncFlush(EncState &e, lp_line_t (&z)[LP_ZLINES])
    {
#pragma HLS inline
        if (e.lvl > 0)
        {
            if (e.zl < LP_ZLINES)
                z[e.zl.range(15, 0)] = e.acc.range(LP_LW - 1, 0);
            else
                e.ovf = true;
            e.zl++;
        }
    }

    /** Pointer of slot `pe` in an r3-separable word (the TBMem::Read r3 path, on a register word). */
    inline tbp_t DecodeWord(const tb_word_t &w, int pe)
    {
#pragma HLS inline
#pragma HLS array_partition variable = TB_R3_GRP_ROM type = complete
#pragma HLS array_partition variable = TB_R3_SUB_ROM type = complete
        const ap_uint<8> pe8 = pe;
        const ap_uint<7> g = TB_R3_GRP_ROM[pe8];
        const ap_uint<3> k = TB_R3_SUB_ROM[pe8];
        const ap_uint<8> b = w.range(8 * g + 7, 8 * g);
        const ap_uint<2> fl = w.range(TB_FLAG_BASE + 2 * pe + 1, TB_FLAG_BASE + 2 * pe);
        const ap_uint<2> h = TBMem::R3Decode(b, k);
        return (tbp_t)(((ap_uint<4>)fl << 2) | (ap_uint<4>)h);
    }

    /** Expand one record (its bytes at the bottom of `rb`) into a full r3-separable word; absent bytes = 0.
     *  Three independent segments: H bytes at 0, I bytes after cntM, D bytes after cntM + cntI. */
    inline tb_word_t Expand(const ap_uint<8 * LP_NP> &rb, const ap_uint<LP_NP> &pr)
    {
#pragma HLS inline
        tb_word_t out = 0;
        // H-source bytes
        ap_uint<6> rk = 0;
        for (int g = 0; g < LP_NG5; g++)
        {
#pragma HLS unroll
            ap_uint<8> b = 0;
            for (int j = 0; j <= g; j++)
            {
#pragma HLS unroll
                if (rk == j) b = rb.range(8 * j + 7, 8 * j);
            }
            if (pr[g]) out.range(8 * g + 7, 8 * g) = b;
            rk += pr[g];
        }
        const ap_uint<6> cntM = rk;
        // I-flag bytes: segment starts at byte cntM
        const ap_uint<16 * LP_NG8> bi = (rb >> (8 * cntM)).range(16 * LP_NG8 - 1, 0);
        ap_uint<6> ri = 0;
        for (int g = 0; g < LP_NG8; g++)
        {
#pragma HLS unroll
            ap_uint<8> b = 0;
            for (int j = 0; j <= g; j++)
            {
#pragma HLS unroll
                if (ri == j) b = bi.range(8 * j + 7, 8 * j);
            }
            for (int j = 0; j < 8; j++)
            {
#pragma HLS unroll
                const int p = 8 * g + j;
                if (p < PE_NUM) out[TB_FLAG_BASE + 2 * p] = pr[LP_NG5 + g] ? (bool)b[j] : false;
            }
            ri += pr[LP_NG5 + g];
        }
        // D-flag bytes: segment starts at byte cntM + cntI
        const ap_uint<8 * LP_NG8> bd = (bi >> (8 * ri)).range(8 * LP_NG8 - 1, 0);
        ap_uint<6> rd = 0;
        for (int g = 0; g < LP_NG8; g++)
        {
#pragma HLS unroll
            ap_uint<8> b = 0;
            for (int j = 0; j <= g; j++)
            {
#pragma HLS unroll
                if (rd == j) b = bd.range(8 * j + 7, 8 * j);
            }
            for (int j = 0; j < 8; j++)
            {
#pragma HLS unroll
                const int p = 8 * g + j;
                if (p < PE_NUM) out[TB_FLAG_BASE + 2 * p + 1] = pr[LP_NG5 + LP_NG8 + g] ? (bool)b[j] : false;
            }
            rd += pr[LP_NG5 + LP_NG8 + g];
        }
        return out;
    }

    /** Traceback over the LP store. Same FSM (ALIGN_TYPE StateInit/StateMapping) and the same next-address rule as
     *  Traceback::TracebackFixedSize, on (chunk, pe, word-in-chunk) coordinates. */
    inline void TracebackLP(
        const tb_word_t (&stage)[LP_SDEPTH],
        const lp_pres_t (&pres)[LP_NENC * LP_NWMAX], const lp_ckpt_t (&ckpt)[LP_NENC * LP_NCKPT],
        const lp_line_t (&z)[LP_ZLINES],
        tbr_t (&traceback_out)[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH],
        int ck_idx, int pe_idx, int w_idx, int v_row, int v_col, int ref_len
#ifdef FAST_TBOUT
        , idx_t &tb_len
#endif
        )
    {
        const int nw = ref_len + PE_NUM - 1;
        const int last = ck_idx;

        int pe = pe_idx, w = w_idx, chunk = ck_idx;
        int w_id = 0;
        tbr_t navigation = AL_MMI;
        TB_STATE state;
        ALIGN_TYPE::Traceback::StateInit(DecodeWord(stage[w], pe), state);

        // reader state
        bool r_run = false; // reader positioned in chunk r_chunk
        int r_chunk = -1;
        // traceback position as the reader sees it: one iteration late (a register), so no traceback logic is
        // chained into the reader's memory addresses; the traceback only descends, so a late view is safe
        int rw_d = w_idx, rc_d = ck_idx;
        // chunk bases of the next restart (chunks are entered strictly in descending order: last-1, last-2, ...)
        int nx_pbase = (last > 0 ? last - 1 : 0) * LP_NWMAX, nx_cbase = (last > 0 ? last - 1 : 0) * LP_NCKPT;
        int r_pbase = 0, r_cbase = 0;
        int ra = 0;         // last produced word (window[0])
        int nprod = 0;      // valid window entries
        ap_uint<16> za = 0; // Z line holding the next record's first byte
        ap_uint<6> ptr = 0; // byte offset of the next record in line za
        tb_word_t win[LP_WIN];
#pragma HLS array_partition variable = win type = complete
#ifndef __SYNTHESIS__
        long iters = 0, restarts = 0;
#endif

    TracebackLoopLP:
        while (navigation != AL_END)
        {
#pragma HLS PIPELINE II = 1
#ifndef __SYNTHESIS__
            iters++;
#endif
            // traceback position at the start of the iteration (the reader only sees these)
            const int tw = w, tc = chunk;

            // ---- traceback step: staging (last chunk) or reader window ----
            const tb_word_t sw = stage[tw < LP_NWMAX ? tw : 0]; // last chunk: flip 0, ascending
            const bool in_last = (tc == last);
            const int d = tw - ra;
            const bool in_win = r_run && (r_chunk == tc) && d >= 0 && d < nprod;
            tb_word_t ww = win[0];
            for (int i = 1; i < LP_WIN; i++)
            {
#pragma HLS unroll
                if (d == i) ww = win[i];
            }
            if (in_last || in_win)
            {
                const tbp_t tbptr = DecodeWord(in_last ? sw : ww, pe);
                ALIGN_TYPE::Traceback::StateMapping(tbptr, state, navigation);
                traceback_out[w_id++] = navigation;
                if (v_row <= 0 || v_col <= 0)
                {
                    navigation = AL_END;
                }
                else if (navigation == AL_INS)
                {
                    w--;
                    v_col--;
                }
                else if (navigation == AL_DEL)
                {
                    if (pe == 0)
                    {
                        pe = PE_NUM - 1;
                        w += PE_NUM - 1;
                        chunk--;
                    }
                    else
                    {
                        pe--;
                        w--;
                    }
                    v_row--;
                }
                else if (navigation == AL_MMI)
                {
                    if (pe == 0)
                    {
                        pe = PE_NUM - 1;
                        w += PE_NUM - 2;
                        chunk--;
                    }
                    else
                    {
                        pe--;
                        w -= 2;
                    }
                    v_row--;
                    v_col--;
                }
                else if (navigation == AL_NULL)
                {
                }
                else
                {
                    navigation = AL_END;
                }
            }

            // ---- reader (decisions from the lagged traceback position and reader registers only) ----
            const int rtw = rw_d, rtc = rc_d;
            rw_d = tw;
            rc_d = tc;
            const bool r_last = (rtc == last);
            const bool restart = !r_last && !(r_run && r_chunk == rtc);
            const bool produce = !restart && !r_last && r_run && ra > 0 && rtw <= ra + (LP_WIN - 2);
            const int pk0 = restart ? (nw - 1 - rtw) : (nw - ra); // encode index of the entry word / of word ra-1
            const int pk = (pk0 >= 0 && pk0 < LP_NWMAX) ? pk0 : 0;
            const lp_pres_t pent = pres[(restart ? nx_pbase : r_pbase) + pk];
            const lp_ckpt_t cent = ckpt[(restart ? nx_cbase : r_cbase) + pk / LP_G];
            const lp_line_t z0 = z[za & (LP_ZLINES - 1)];
            const lp_line_t z1 = z[(za + 1) & (LP_ZLINES - 1)];
            if (restart)
            {
                za = (ap_uint<16>)(cent + (ap_uint<6>)pent.range(LP_NP + 5, LP_NP));
                ptr = pent.range(LP_NP + 11, LP_NP + 6);
                r_chunk = rtc;
                r_run = true;
                ra = rtw + 1;
                nprod = 0;
                r_pbase = nx_pbase;
                r_cbase = nx_cbase;
                nx_pbase -= LP_NWMAX;
                nx_cbase -= LP_NCKPT;
#ifndef __SYNTHESIS__
                restarts++;
#endif
            }
            else if (produce)
            {
                const ap_uint<LP_NP> pr = pent.range(LP_NP - 1, 0);
                const ap_uint<2 * LP_LW> two = ((ap_uint<2 * LP_LW>)z1 << LP_LW) | (ap_uint<2 * LP_LW>)z0;
                const ap_uint<8 * LP_NP> rb = (two >> (8 * ptr)).range(8 * LP_NP - 1, 0);
                const tb_word_t ex = Expand(rb, pr);
                for (int i = LP_WIN - 1; i > 0; i--)
                {
#pragma HLS unroll
                    win[i] = win[i - 1];
                }
                win[0] = ex;
                ra--;
                nprod = nprod < LP_WIN ? nprod + 1 : LP_WIN;
                ap_uint<7> cnt = 0;
                for (int g = 0; g < LP_NP; g++)
                {
#pragma HLS unroll
                    cnt += pr[g];
                }
                ap_uint<7> np = (ap_uint<7>)ptr + cnt;
                if (np >= LP_LB)
                {
                    np -= LP_LB;
                    za++;
                }
                ptr = np;
            }
        }
        traceback_out[w_id] = AL_END;
#ifdef FAST_TBOUT
        tb_len = w_id + 1; // [dphls_affine_fast] entries written, including the AL_END terminator
#endif
#ifndef __SYNTHESIS__
        if (!Stats().empty())
        {
            Stats().back().tb_iters = iters;
            Stats().back().tb_steps = w_id;
            Stats().back().restarts = restarts;
        }
#endif
    }
}

#endif // TB_LP
#endif // DP_HLS_LP_AFF_H
