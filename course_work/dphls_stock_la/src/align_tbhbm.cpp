// E7 variant: traceback pointers go off-chip. Each block streams its packed wavefront words
// (TB_SCHEME 1 = binary 2*PE bits, 2 = radix-3 8*ceil(PE/5) bits) to its own m_axi port (one per
// block, mapped to HBM pseudo-channels by connectivity), concurrently with the DP compute (dataflow).
// No on-chip TB memory, no on-chip traceback: the host traces back from the HBM dump.
// The wavefront loop body is a copy of Align::Rectangular::ChunkCompute (src/align.cpp) with
// ArrangeTBP replaced by a stream write; PE, scoring and max/coordinate logic are unchanged.
#include <hls_stream.h>
#include <ap_int.h>
#include "align.h"
#include "params.h"
#include "tb_mem.h"

#if TB_SCHEME == 0
#error "E7 (seq_align_tbhbm) needs a merged scheme: TB_SCHEME=1 (bin) or 2 (r3)"
#endif

typedef ap_uint<512> beat_t;
typedef hls::stream<tb_word_t> tb_stream_t;

namespace E7
{
    static void ChunkCompute(
        idx_t chunk_row_offset, input_char_block_t &local_query, const char_t (&reference)[MAX_REFERENCE_LENGTH],
        chunk_col_scores_inf_t &init_col_scr, score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH],
        idx_t &p_col_offset, idx_t ck_idx, idx_t global_query_length, idx_t query_length, idx_t reference_length,
        const bool (&col_pred)[PE_NUM], const Penalties &penalties, ScorePack (&max)[PE_NUM], tb_stream_t &tb_out)
    {
        bool predicate[PE_NUM];
        bool row_pred[PE_NUM];
        Utils::Init::ArrSet<bool, PE_NUM>(predicate, false);
        Utils::Init::ArrSet<bool, PE_NUM>(row_pred, false);
        char_t local_reference[PE_NUM];
        tbp_vec_t tbp_out;
        dp_mem_block_t dp_mem;
        score_vec_t score_buff[PE_NUM + 1];
#pragma HLS array_partition variable = local_query type = complete
#pragma HLS array_partition variable = local_reference type = complete
#pragma HLS array_partition variable = dp_mem type = complete
#pragma HLS array_partition variable = tbp_out type = complete
        dp_mem[0][0] = init_col_scr[0];
    Iterating_Wavefronts:
        for (idx_t i = 0; i < reference_length + query_length - 1; i++)
        {
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false
            Align::Rectangular::MapPredicate(i, reference_length, query_length, row_pred, col_pred, predicate);
            Align::ShiftReference(local_reference, reference, i, reference_length);
            Align::PrepareScoreBuffer(score_buff, i, init_col_scr, init_row_scr);
            Align::UpdateDPMemSep(dp_mem, score_buff);
            PE::PEUnrollSep(dp_mem, local_query, local_reference, penalties, score_buff, tbp_out);
            tb_out.write(TBMem::Pack(tbp_out));  // one word per wavefront, in p_col order
            Align::PreserveRowScore(init_row_scr, score_buff[PE_NUM], predicate[PE_NUM - 1], idx_t(i - PE_NUM + 1));
            ALIGN_TYPE::UpdatePEMaximum(score_buff, max, chunk_row_offset, i, p_col_offset, ck_idx, predicate,
                                        global_query_length, reference_length);
            p_col_offset++;
        }
    }

    static void Compute(const char_t (&query)[MAX_QUERY_LENGTH], const char_t (&reference)[MAX_REFERENCE_LENGTH],
                        const idx_t query_length, const idx_t reference_length, const Penalties &penalties,
                        idx_t &tb_i, idx_t &tb_j, tb_stream_t &tb_out)
    {
        score_vec_t init_col_score[MAX_QUERY_LENGTH];
        score_vec_t init_row_score[MAX_REFERENCE_LENGTH];
        bool col_pred[PE_NUM];
#pragma HLS bind_storage variable = init_row_score type = ram_t2p impl = bram
        idx_t p_cols;
        ScorePack maximum;
        ScorePack local_max[PE_NUM];
#pragma HLS aggregate variable = local_max
        ALIGN_TYPE::InitializeScores(init_col_score, init_row_score, penalties);
        ALIGN_TYPE::InitializeMaxScores(local_max, query_length, reference_length);
        char_t local_query[PE_NUM];
        chunk_col_scores_inf_t local_init_col_score;
        local_init_col_score[PE_NUM] = score_vec_t(0);
    Iterating_Chunks:
        for (idx_t i = 0, ic = 0, p_col_offsets = 0; i < query_length; i += PE_NUM, ic++, p_col_offsets += (MAX_REFERENCE_LENGTH + PE_NUM - 1))
        {
            idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);
            Align::PrepareLocals<PE_NUM>(query, local_query, init_col_score, local_init_col_score, col_pred, local_query_length, i);
            p_cols = p_col_offsets;
            ChunkCompute(i, local_query, reference, local_init_col_score, init_row_score, p_cols, ic, query_length,
                         local_query_length, reference_length, col_pred, penalties, local_max, tb_out);
        }
        idx_t max_pe;
        Align::FindMax::ReductionMaxScores(local_max, maximum, max_pe);
        tb_i = maximum.ck * PE_NUM + max_pe;
        tb_j = maximum.p_col - maximum.ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) - max_pe;
    }

    /** Number of wavefront words a (Q, R) alignment produces: sum over chunks of (R + rows_in_chunk - 1). */
    static int NumWords(idx_t q, idx_t r)
    {
        int n = 0;
    CountChunks:
        for (int i = 0; i < MAX_QUERY_LENGTH; i += PE_NUM)
        {
#pragma HLS pipeline II = 1
            if (i < q) n += r + ((PE_NUM < q - i) ? PE_NUM : (q - i)) - 1;
        }
        return n;
    }

    /** Pack W-bit words into 512-bit beats and burst them to HBM. */
    static void Writer(tb_stream_t &in, idx_t q, idx_t r, beat_t *out)
    {
        const int n = NumWords(q, r);
#if (512 % TB_WORD_BITS) == 0
        // binary words divide the beat: fixed slots
        const int SLOTS = 512 / TB_WORD_BITS;
        beat_t acc = 0;
        int slot = 0, beat = 0;
    WriteWords:
        for (int k = 0; k < n; k++)
        {
#pragma HLS pipeline II = 1
            acc.range(TB_WORD_BITS * slot + TB_WORD_BITS - 1, TB_WORD_BITS * slot) = in.read();
            if (++slot == SLOTS || k == n - 1) { out[beat++] = acc; acc = 0; slot = 0; }
        }
#else
        // radix-3 words (e.g. 104 b) straddle beats: bit accumulator with a variable shift
        ap_uint<1024> acc = 0;
        int nb = 0, beat = 0;
    WriteWords:
        for (int k = 0; k < n; k++)
        {
#pragma HLS pipeline II = 1
            acc |= ((ap_uint<1024>)in.read()) << nb;
            nb += TB_WORD_BITS;
            if (nb >= 512)
            {
                out[beat++] = acc.range(511, 0);
                acc >>= 512;
                nb -= 512;
            }
        }
        // tail: the last word may have straddled a beat, leaving 0 < nb < 512 bits still in the accumulator
        if (nb > 0) out[beat] = acc.range(511, 0);
#endif
    }

    static void Block(const char_t (&query)[MAX_QUERY_LENGTH], const char_t (&reference)[MAX_REFERENCE_LENGTH],
                      idx_t q, idx_t r, Penalties pen, idx_t &tb_i, idx_t &tb_j, beat_t *out)
    {
#pragma HLS dataflow
        tb_stream_t s;
#pragma HLS stream variable = s depth = 64
        Compute(query, reference, q, r, pen, tb_i, tb_j, s);
        Writer(s, q, r, out);
    }
}

#define E7_PORT_ARGS_1 beat_t *tb_hbm0
#define E7_PORT_ARGS_2 E7_PORT_ARGS_1, beat_t *tb_hbm1
#define E7_PORT_ARGS_4 E7_PORT_ARGS_2, beat_t *tb_hbm2, beat_t *tb_hbm3
#define E7_PORT_ARGS_8 E7_PORT_ARGS_4, beat_t *tb_hbm4, beat_t *tb_hbm5, beat_t *tb_hbm6, beat_t *tb_hbm7
#define E7_PORT_ARGS_16 E7_PORT_ARGS_8, beat_t *tb_hbm8, beat_t *tb_hbm9, beat_t *tb_hbm10, beat_t *tb_hbm11, \
    beat_t *tb_hbm12, beat_t *tb_hbm13, beat_t *tb_hbm14, beat_t *tb_hbm15
#define E7_CAT(a, b) a##b
#define E7_XCAT(a, b) E7_CAT(a, b)
#define E7_PORT_ARGS E7_XCAT(E7_PORT_ARGS_, N_BLOCKS)

#define E7_PORT(i) _Pragma(E7_STR(HLS INTERFACE m_axi port = tb_hbm##i bundle = gmem_tb##i offset = slave depth = E7_BEATS max_widen_bitwidth = 512))
#define E7_STR(x) #x

extern "C" void seq_align_tbhbm(char_t (&querys)[MAX_QUERY_LENGTH][N_BLOCKS], char_t (&references)[MAX_REFERENCE_LENGTH][N_BLOCKS],
                                idx_t (&query_lengths)[N_BLOCKS], idx_t (&reference_lengths)[N_BLOCKS],
                                const Penalties (&penalties)[N_BLOCKS], idx_t (&tb_is)[N_BLOCKS], idx_t (&tb_js)[N_BLOCKS],
                                E7_PORT_ARGS)
{
#define E7_BEATS ((TBMEM_SIZE * TB_WORD_BITS + 511) / 512)
#pragma HLS INTERFACE m_axi port = querys bundle = gmem0 offset = slave depth = MAX_QUERY_LENGTH * N_BLOCKS
#pragma HLS INTERFACE m_axi port = references bundle = gmem0 offset = slave depth = MAX_REFERENCE_LENGTH * N_BLOCKS
#pragma HLS INTERFACE m_axi port = query_lengths bundle = gmem1 offset = slave depth = N_BLOCKS
#pragma HLS INTERFACE m_axi port = reference_lengths bundle = gmem1 offset = slave depth = N_BLOCKS
#pragma HLS INTERFACE m_axi port = penalties bundle = gmem1 offset = slave depth = N_BLOCKS
#pragma HLS INTERFACE m_axi port = tb_is bundle = gmem2 offset = slave depth = N_BLOCKS
#pragma HLS INTERFACE m_axi port = tb_js bundle = gmem2 offset = slave depth = N_BLOCKS
    E7_PORT(0)
#if N_BLOCKS >= 2
    E7_PORT(1)
#endif
#if N_BLOCKS >= 4
    E7_PORT(2) E7_PORT(3)
#endif
#if N_BLOCKS >= 8
    E7_PORT(4) E7_PORT(5) E7_PORT(6) E7_PORT(7)
#endif
#if N_BLOCKS >= 16
    E7_PORT(8) E7_PORT(9) E7_PORT(10) E7_PORT(11) E7_PORT(12) E7_PORT(13) E7_PORT(14) E7_PORT(15)
#endif
    char_t querys_b[N_BLOCKS][MAX_QUERY_LENGTH];
    char_t references_b[N_BLOCKS][MAX_REFERENCE_LENGTH];
    idx_t ql[N_BLOCKS], rl[N_BLOCKS], tbi[N_BLOCKS], tbj[N_BLOCKS];
    Penalties pen[N_BLOCKS];
#pragma HLS array_partition variable = querys_b type = complete dim = 1
#pragma HLS array_partition variable = references_b type = complete dim = 1
#pragma HLS array_partition variable = ql type = complete
#pragma HLS array_partition variable = rl type = complete
#pragma HLS array_partition variable = tbi type = complete
#pragma HLS array_partition variable = tbj type = complete
#pragma HLS array_partition variable = pen type = complete
CopyQuerys:
    for (idx_t i = 0; i < MAX_QUERY_LENGTH; i++)
    {
#pragma HLS PIPELINE II = 1
        for (idx_t j = 0; j < N_BLOCKS; j++) querys_b[j][i] = querys[i][j];
    }
CopyReferences:
    for (idx_t i = 0; i < MAX_REFERENCE_LENGTH; i++)
    {
#pragma HLS PIPELINE II = 1
        for (idx_t j = 0; j < N_BLOCKS; j++) references_b[j][i] = references[i][j];
    }
    for (int i = 0; i < N_BLOCKS; i++) { ql[i] = query_lengths[i]; rl[i] = reference_lengths[i]; pen[i] = penalties[i]; }

    E7::Block(querys_b[0], references_b[0], ql[0], rl[0], pen[0], tbi[0], tbj[0], tb_hbm0);
#if N_BLOCKS >= 2
    E7::Block(querys_b[1], references_b[1], ql[1], rl[1], pen[1], tbi[1], tbj[1], tb_hbm1);
#endif
#if N_BLOCKS >= 4
    E7::Block(querys_b[2], references_b[2], ql[2], rl[2], pen[2], tbi[2], tbj[2], tb_hbm2);
    E7::Block(querys_b[3], references_b[3], ql[3], rl[3], pen[3], tbi[3], tbj[3], tb_hbm3);
#endif
#if N_BLOCKS >= 8
    E7::Block(querys_b[4], references_b[4], ql[4], rl[4], pen[4], tbi[4], tbj[4], tb_hbm4);
    E7::Block(querys_b[5], references_b[5], ql[5], rl[5], pen[5], tbi[5], tbj[5], tb_hbm5);
    E7::Block(querys_b[6], references_b[6], ql[6], rl[6], pen[6], tbi[6], tbj[6], tb_hbm6);
    E7::Block(querys_b[7], references_b[7], ql[7], rl[7], pen[7], tbi[7], tbj[7], tb_hbm7);
#endif
#if N_BLOCKS >= 16
    E7::Block(querys_b[8], references_b[8], ql[8], rl[8], pen[8], tbi[8], tbj[8], tb_hbm8);
    E7::Block(querys_b[9], references_b[9], ql[9], rl[9], pen[9], tbi[9], tbj[9], tb_hbm9);
    E7::Block(querys_b[10], references_b[10], ql[10], rl[10], pen[10], tbi[10], tbj[10], tb_hbm10);
    E7::Block(querys_b[11], references_b[11], ql[11], rl[11], pen[11], tbi[11], tbj[11], tb_hbm11);
    E7::Block(querys_b[12], references_b[12], ql[12], rl[12], pen[12], tbi[12], tbj[12], tb_hbm12);
    E7::Block(querys_b[13], references_b[13], ql[13], rl[13], pen[13], tbi[13], tbj[13], tb_hbm13);
    E7::Block(querys_b[14], references_b[14], ql[14], rl[14], pen[14], tbi[14], tbj[14], tb_hbm14);
    E7::Block(querys_b[15], references_b[15], ql[15], rl[15], pen[15], tbi[15], tbj[15], tb_hbm15);
#endif
    for (int i = 0; i < N_BLOCKS; i++) { tb_is[i] = tbi[i]; tb_js[i] = tbj[i]; }
}
