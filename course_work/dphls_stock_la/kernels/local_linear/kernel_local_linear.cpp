#ifndef VPP_CLI
#include "../../include/frontend.h"
#else
#include "frontend.h"
#endif

#if TB_SCHEME == 2 && !SW_ORIGIN && !SW_RUNSCORE
#error "radix-3 storage needs 3-state pointers: build local_linear r3 with SW_ORIGIN=1|2 or SW_RUNSCORE=1"
#endif
#if SW_ORIGIN && SW_RUNSCORE
#error "pick one END-free technique"
#endif

// >>> Global Linear Implementation >>>
void LocalLinear::InitializeScores(
    score_vec_t (&init_col_scr)[MAX_QUERY_LENGTH],
    score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH],
    Penalties penalties)
{
#if SW_ORIGIN
    // Row -1 / column -1: score 0 and the sentinel origin (score_vec_t(type_t) constructor).
    for (int i = 0; i < MAX_QUERY_LENGTH; i++) init_col_scr[i] = score_vec_t((type_t)0);
    for (int j = 0; j < MAX_REFERENCE_LENGTH; j++) init_row_scr[j] = score_vec_t((type_t)0);
#else
    Utils::Init::Linspace<type_t, 1>(init_col_scr, 0, 0, (type_t)0, 0);
    Utils::Init::Linspace<type_t, 1>(init_row_scr, 0, 0, (type_t)0, 0);
#endif
}

void LocalLinear::PE::Compute(char_t local_query_val,
                              char_t local_reference_val,
                              score_vec_t up_prev,
                              score_vec_t diag_prev,
                              score_vec_t left_prev,
                              const Penalties penalties,
#if SW_ORIGIN
                              const org_t here,
#endif
                              score_vec_t &write_score,
                              tbp_t &write_traceback)
{
#if SW_ORIGIN
    org_t org = left_prev.o;
#endif
    const type_t ins = left_prev[0] + penalties.linear_gap;
    const type_t del = up_prev[0] + penalties.linear_gap;

    const type_t match = (local_query_val == local_reference_val) ? diag_prev[0] + penalties.match : diag_prev[0] + penalties.mismatch;

    type_t max_value = ins;
    write_traceback = TB_LEFT;

    if (max_value < match)
    {
        max_value = match;
        write_traceback = TB_DIAG;
#if SW_ORIGIN
        org = diag_prev.o;
#endif
    }

    if (max_value < del)
    {
        max_value = del;
        write_traceback = TB_UP;
#if SW_ORIGIN
        org = up_prev.o;
#endif
    }

#if defined(SW_ZERO_WINS) && SW_ZERO_WINS
    if (max_value <= (type_t)0)  // reference for (a): "0 wins ties"
#else
    if (max_value < (type_t)0)
#endif
    {
        max_value = 0;
#if SW_ORIGIN || SW_RUNSCORE
        // END-free: keep the direction just chosen (any of the 3 trits is fine, traceback never decodes it).
#if SW_ORIGIN
        org = here;
#endif
#else
        write_traceback = TB_END;
#endif
    }

#if SW_ORIGIN
    write_score.v = max_value;
    write_score.o = org;
#else
    write_score = max_value;
#endif
}

void LocalLinear::UpdatePEMaximum(
    const wavefront_scores_inf_t scores,
    ScorePack (&max)[PE_NUM],
    const idx_t chunk_row_offset, const idx_t wavefront,
    const idx_t p_col, const idx_t ck_idx,
    const bool (&predicate)[PE_NUM],
    const idx_t query_len, const idx_t ref_len)
{

    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
        if (predicate[i])
        {
            if (scores[i + 1][LAYER_MAXIMIUM] > max[i].score)
            {
                max[i].score = scores[i + 1][LAYER_MAXIMIUM];
                max[i].p_col = p_col;
                max[i].ck = ck_idx;
#if SW_ORIGIN
                max[i].org = scores[i + 1].o;
#endif
            }
        }
    }
}

void LocalLinear::InitializeMaxScores(ScorePack (&max)[PE_NUM], idx_t qry_len, idx_t ref_len)
{
    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
        max[i].score = NINF;
        max[i].ck = 0;
        max[i].p_col = 0;
#if SW_ORIGIN
        max[i].org = SW_ORG_SENTINEL;
#endif
    }
}

void LocalLinear::Traceback::StateInit(tbp_t tbp, TB_STATE &state)
{
}

void LocalLinear::Traceback::StateMapping(tbp_t tbp, TB_STATE &state, tbr_t &navigation)
{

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
    else if (tbp == TB_END)
    {
        navigation = AL_END;
    }
    else
    {
        navigation = AL_END;
    }
}

// <<< Global Linear Implementation <<<