/**
 * @file dp_hls_common.h
 * @brief Declaration of types used by DP-HLS internally, referred from the user defined params.h file.   
 */

#ifndef DP_HLS_DP_HLS_COMMON_H
#define DP_HLS_DP_HLS_COMMON_H

#define RECTANGULAR 0
#define FIXED 1

#include "params.h"

/**
 * @var PRAGMA_PE_NUM
 * @brief Number of processing elements, defined for use in pragma derivatives 
 */
const int PRAGMA_PE_NUM = PE_NUM;

/**
 * @var PRAGMA_N_BLOCKS
 * @brief Number of blocks, defined for use in pragma derivatives
 */
const int PRAGMA_N_BLOCKS = N_BLOCKS;

/**
 * @typedef score_vec_t
 * @brief Vector of scores, used to store the scores of each layer in the same coordiante in the DP matrix.
 * 
 */
typedef hls::vector<type_t, N_LAYERS> score_vec_t;

/**
 * @struct ScorePack
 * @brief A structure to hold score and index information.
 *
 * Each PE will have such a instance of ScorePack to keep track of it's local maximum/minimum score and the corresponding index in the score matrixs.
 * 
 * @var ScorePack::score
 * The score value.
 * @var ScorePack::ck
 * The chunk index.
 * @var ScorePack::p_col
 * The column index.
 */
struct ScorePack{
    type_t score;
    idx_t ck;
    idx_t p_col;
};

#ifndef FAST_KB // short150: the short kernel (FAST_KB) decouples PE_NUM from the I/O length (short_top.cpp asserts)
static_assert(MAX_QUERY_LENGTH % PE_NUM == 0, "MAX_QUERY_LENGTH must divide PE_NUM, compilation terminated!");
#endif

/**
 * @def CK_NUM
 * @brief Defines the number of chunks (CK) based on the maximum query length and the number of processing elements.
 */
#define CK_NUM (MAX_QUERY_LENGTH / PE_NUM)

// Determine the memory size for different banding strategy.
#if defined(BANDING)
#if BANDING == 0
#define BANDING_NAMESPACE Rectangular
// TB_CK_STRIDE: store words per strip (chunk). FAST_WF2 stores two wavefronts per word, so the stride is rounded
// up to an even number (pairs never straddle a strip). TB_VCW: the traceback's column step to the strip above.
#ifdef FAST_WF2
#define TB_CK_STRIDE (((MAX_REFERENCE_LENGTH + PE_NUM - 1) + 1) / 2 * 2)
#else
#define TB_CK_STRIDE (MAX_REFERENCE_LENGTH + PE_NUM - 1)
#endif
#define TB_VCW (TB_CK_STRIDE - PE_NUM + 1)
#define TBMEM_SIZE (CK_NUM * TB_CK_STRIDE)
#define TB_CHUNK_WIDTH TB_CK_STRIDE
#define BANDWIDTH 0  // Just put here to make the fixed banded kernel compilable in rectangular mode. 
#elif BANDING == 1
#ifndef BANDWIDTH
#error "BANDWIDTH must be defined in fixed banding kernel, please define BANDWIDTH."
#endif
#define BANDING_NAMESPACE Fixed
#define TBMEM_SIZE (CK_NUM * (2 * BANDWIDTH + PE_NUM - 1 + PE_NUM - 1))
#define TB_CHUNK_WIDTH (2 * BANDWIDTH + PE_NUM - 1 + PE_NUM - 1)
#else
#error  "This Banding Strategy is not Supported. "
#endif
#else
#error "Banding Strategy is not Defined, Please define a banding strategy."
#endif


//typedef hls::vector<type_t, N_LAYERS> score_vec_t;
typedef score_vec_t init_col_score_block_t[MAX_QUERY_LENGTH];
typedef score_vec_t init_row_score_block_t[MAX_REFERENCE_LENGTH];
typedef score_vec_t wavefront_scores_t[PE_NUM];
typedef score_vec_t wavefront_scores_inf_t[PE_NUM+1];  // chunk column scores inflated
typedef score_vec_t dp_mem_block_t[PE_NUM+1][2];
typedef score_vec_t chunk_col_scores_inf_t[PE_NUM+1];  // chunk column scores inflated
typedef hls::vector<idx_t, PE_NUM> idx_vec_t;
typedef tbp_t tbp_vec_t[PE_NUM];
typedef char_t input_char_block_t[PE_NUM];

// Define Traceback Navigation Values
typedef ap_uint<3> tbr_t;  // Traecback Result Type
#define AL_END (tbr_t) 0b000  // 0 stopping condition
#define AL_INS (tbr_t) 0b001  // 1 Align Insertion
#define AL_MMI (tbr_t) 0b010  // 2 Align Match/Mismatch
#define AL_DEL (tbr_t) 0b011  // 3 Align Deletion
#define AL_NULL (tbr_t) 0b100  // 4 Do not change coordinate

typedef tbr_t traceback_buf_t[MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH];

#include "fast.h"

#endif //DP_HLS_DP_HLS_COMMON_H
