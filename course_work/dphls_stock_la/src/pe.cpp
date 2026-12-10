#include <hls_vector.h>


#ifndef VPP_CLI
#include "../include/PE.h"
#include "../include/params.h"
#include "../include/frontend.h"
#else
#include "PE.h"
#include "params.h"
#include "frontend.h"
#endif

#ifdef CMAKEDEBUG
#include <cstdio>
#include "host_utils.h"
#endif


void PE::PEUnroll(
    score_vec_t (&dp_mem)[PE_NUM + 1][3], 
    const input_char_block_t qry, 
    const input_char_block_t ref, 
    const Penalties penalties, 
#ifdef LOCAL_TRANSITION_MATRIX
    const type_t (&transitions)[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
    tbp_vec_t &tbp)
{
#pragma HLS array_partition variable = dp_mem dim = 0 type = complete
#pragma HLS array_partition variable = tbp type = complete

    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
        ALIGN_TYPE::PE::Compute(
            qry[i],
            ref[i],
            dp_mem[i][1],
            dp_mem[i][2],
            dp_mem[i+1][1],
            penalties,
#ifdef LOCAL_TRANSITION_MATRIX
            transitions[i], 
#endif
#if SW_ORIGIN
            SW_ORG_SENTINEL,  // deprecated path, unused by the rectangular kernel
#endif
            dp_mem[i+1][0],
            tbp[i]);
    }
}

void PE::PEUnrollSep(
    dp_mem_block_t &dp_mem,
    const input_char_block_t &qry,
    const input_char_block_t &ref, 
    const Penalties penalties, 
#ifdef LOCAL_TRANSITION_MATRIX
    const type_t (&local_transitions)[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
#if SW_ORIGIN
    const idx_t chunk_row_offset, const idx_t wavefront,
#endif
    wavefront_scores_inf_t &score,
    tbp_vec_t &tbp)
{
#pragma HLS array_partition variable = dp_mem dim = 0 type = complete
#pragma HLS array_partition variable = tbp type = complete
#pragma HLS array_partition variable = score type = complete

#if SW_ORIGIN == 2
    // PE i computes cell (chunk_row_offset + i, wavefront - i): the anti-diagonal is shared by the whole wavefront.
    const org_t here_diag = (org_t)(chunk_row_offset + wavefront);
#endif
    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
#if SW_ORIGIN == 1
        org_t here = 0;  // sentinel bit (MSB) clear
        here.range(SW_OI_BITS + SW_OJ_BITS - 1, SW_OJ_BITS) = (ap_uint<SW_OI_BITS>)(chunk_row_offset + i);
        here.range(SW_OJ_BITS - 1, 0) = (ap_uint<SW_OJ_BITS>)(wavefront - i);
#endif
        ALIGN_TYPE::PE::Compute(
            qry[i],
            ref[i],
            dp_mem[i][0],
            dp_mem[i][1],
            dp_mem[i+1][0],
            penalties,
#ifdef LOCAL_TRANSITION_MATRIX
            local_transitions[i], 
#endif
#if SW_ORIGIN == 1
            here,
#elif SW_ORIGIN == 2
            here_diag,
#endif
            score[i+1],
            tbp[i]);
    }
}

void PE::PEUnrollFixedSep(
    const dp_mem_block_t dp_mem,
    const input_char_block_t qry,
    const input_char_block_t ref,
    const Penalties penalties, 
#ifdef LOCAL_TRANSITION_MATRIX
    const type_t (&transitions)[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
    wavefront_scores_inf_t &score,
    tbp_vec_t &tbp){

#pragma HLS array_partition variable = dp_mem dim = 0 type = complete
#pragma HLS array_partition variable = tbp type = complete
#pragma HLS array_partition variable = score type = complete

    for (int i = 0; i < PE_NUM; i++)
    {
#pragma HLS unroll
        // FIXME: I can probably fuse the predicate and feeding NINF logic here. 
        ALIGN_TYPE::PE::Compute(
            qry[i],
            ref[i],
            dp_mem[i][0],
            dp_mem[i][1],
            dp_mem[i+1][0],
            penalties,
#ifdef LOCAL_TRANSITION_MATRIX
            transitions[i],
#endif
#if SW_ORIGIN
            SW_ORG_SENTINEL,  // fixed-banding path: origin tracking not implemented (rectangular only)
#endif
            score[i+1],
            tbp[i]);
#ifdef CMAKEDEBUG
//        printf("PE %d: V Col: %d, Qry: %c, Ref: %c, Up: %f, Diag: %f, Left: %f, Out: %f\n",
//        i, v_cols[i],
//        HostUtils::Sequence::num_to_base(qry[i]), HostUtils::Sequence::num_to_base(ref[i]),
//        v_cols[i] == u_lim[i] ? score_vec_t(NINF)[0].to_float() : dp_mem[i][0][0].to_float(),
//        dp_mem[i][1][0].to_float(),
//        v_cols[i] == l_lim[i] ? score_vec_t(NINF)[0].to_float() : dp_mem[i+1][0][0].to_float(),
//        score[i+1][0].to_float());
#endif
    }
#ifdef CMAKEDEBUG
    // printf("\n");
#endif
}