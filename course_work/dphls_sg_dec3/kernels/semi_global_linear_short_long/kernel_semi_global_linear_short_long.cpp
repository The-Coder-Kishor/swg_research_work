// dphls_semiglobal_fast (2026-10-19): upstream third_party/DP-HLS/kernels/semi_global_linear_short_long kernel, unchanged
// except for the SG_MAX1 option (default off = upstream code):
//   SG_MAX1  the upstream UpdatePEMaximum keeps PE_NUM ScorePacks with one comparator each, but only the PE holding
//            row query_len-1 can ever update (the other PE_NUM-1 packs stay NINF). SG_MAX1 keeps that one tracker in
//            slot 0: in the chunk containing row query_len-1, PE r = (query_len-1) - chunk_row_offset is selected
//            (one PE_NUM:1 mux + one comparator, same strict '>' in wavefront order = leftmost column on ties), and
//            AlignStatic (src/align.cpp) takes maximum = slot 0, max_pe = (query_len-1) % PE_NUM instead of the
//            PE reduction. Identical output whenever the last-row maximum exceeds NINF, which holds for every input
//            (last-row scores are >= query_len*min(mismatch, 2*gap) > NINF for the supported L / type_t).
#ifndef VPP_CLI
#include "../../include/frontend.h"
#else
#include "frontend.h"
#endif

// >>> Overlap Linear Align Prefix with Suffix >>>
void SemiGlobalLinearShortLong::InitializeScores(
    score_vec_t (&init_col_scr)[MAX_QUERY_LENGTH],
    score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH],
    Penalties penalties)
{
    Utils::Init::Linspace<type_t, 1>(init_col_scr, 0, 0, (type_t) 0, penalties.linear_gap);
    Utils::Init::Linspace<type_t, 1>(init_row_scr, 0, 0, (type_t) 0, 0);
}


void SemiGlobalLinearShortLong::PE::Compute(char_t local_query_val,
                char_t local_reference_val,
                score_vec_t up_prev,
                score_vec_t diag_prev,
                score_vec_t left_prev,
                const Penalties penalties,
                score_vec_t &write_score,
                tbp_t &write_traceback)
{
		const type_t ins = left_prev[0] + penalties.linear_gap;
		const type_t del = up_prev[0] + penalties.linear_gap;

		const type_t match = (local_query_val == local_reference_val) ? diag_prev[0] + penalties.match : diag_prev[0] + penalties.mismatch;

		type_t max_value = ins;
        write_traceback = TB_LEFT;

        if (max_value < match){
            max_value = match;
            write_traceback = TB_DIAG;
        }

        if (max_value < del){
            max_value = del;
            write_traceback = TB_UP;
        }

		write_score = max_value;
}

void SemiGlobalLinearShortLong::UpdatePEMaximum(
    const wavefront_scores_inf_t scores,
    ScorePack (&max)[PE_NUM],
    const idx_t chunk_row_offset, const idx_t wavefront,
    const idx_t p_cols, const idx_t ck_idx,
    const bool (&predicate)[PE_NUM],
    const idx_t query_len, const idx_t ref_len){
#ifdef SG_MAX1
    // The selected PE is found with constant indices only (an unrolled compare against r): a dynamic index
    // scores[r + 1] made HLS keep score_buff in a RAM and the wavefront loop fell to II=2 (first build round).
    const idx_t r = query_len - 1 - chunk_row_offset;  // row of the last query position inside this chunk
    type_t v = NINF;
    bool p = false;
    for (int k = 0; k < PE_NUM; k++)
    {
#pragma HLS unroll
        if (k == r)
        {
            v = scores[k + 1][LAYER_MAXIMIUM];
            p = predicate[k];
        }
    }
    if (p && v > max[0].score)
    {
        max[0].score = v;
        max[0].p_col = p_cols;
        max[0].ck = ck_idx;
    }
#else

    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
        if (predicate[i])
        {
            if (scores[i + 1][LAYER_MAXIMIUM] > max[i].score)
            {
                // Notice this filtering condition compared to the Local Affine kernel. 
                // if ((chunk_offset + i == query_len - 1) || (pe_offset[i] == ref_len - 1))  // last row or last column
                if (i + chunk_row_offset == query_len - 1 )
                { // So we are at the last row or last column
                    max[i].score = scores[i + 1][LAYER_MAXIMIUM];
                    max[i].p_col = p_cols;
                    max[i].ck = ck_idx;
                }
            }
        }
    }
#endif
}

void SemiGlobalLinearShortLong::InitializeMaxScores(ScorePack (&max)[PE_NUM], idx_t qry_len, idx_t ref_len){
#ifdef SG_MAX1
    max[0].score = NINF;
    max[0].p_col = 0;
    max[0].ck = 0;
#else
    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
        max[i].score = NINF; // Need a custom struct for finding the negative infinity
        max[i].p_col = 0;
        max[i].ck = 0;
    }
#endif
}

void SemiGlobalLinearShortLong::Traceback::StateInit(tbp_t tbp, TB_STATE &state){
    if (tbp == TB_DIAG)
    {
        state = TB_STATE::MM;
    }
    else if (tbp == TB_UP)
    {
        state = TB_STATE::DEL;
    }
    else if (tbp == TB_LEFT)
    {
        state = TB_STATE::INS;
    }
    else
    {
        state = TB_STATE::END; // Unknown Direction
        // Unknown Direction
    }
}

void SemiGlobalLinearShortLong::Traceback::StateMapping(tbp_t tbp, TB_STATE &state, tbr_t &navigation){

    if (tbp == TB_DIAG)
    {
        navigation = AL_MMI;
    }
    else if (tbp == TB_UP)
    {
        navigation = AL_DEL;
    }
    else if (tbp == TB_LEFT)
    {
        navigation = AL_INS;
    }
    else
    {
        state = TB_STATE::END; // Unknown Direction
        navigation = AL_END;
    }
    // std::cout << "Navigation is: " << navigation << std::endl;
}

// <<< Overlap Linear Align Prefix with Suffix <<<
