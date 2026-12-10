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
#ifndef SW_ORIGIN
#define SW_ORIGIN 0
#endif
#ifndef SW_RUNSCORE
#define SW_RUNSCORE 0
#endif

#if SW_ORIGIN
/*
 * END-free Smith-Waterman, technique (b) "origin tracking" (IDEAS.md #7, notes/local/RESULTS.md).
 * Every DP score carries the origin of its best path: copied from the predecessor the pointer selects, and
 * reset to the cell itself when DP-HLS would have written END. Virtual boundary cells (row -1 / column -1)
 * carry a sentinel that no traceback cell can match. The origin therefore rides through every score buffer
 * (dp_mem shift registers, init_row_scr chunk-boundary buffer, ScorePack maximum) with no other plumbing.
 *   SW_ORIGIN 1: origin = (i, j) plus a sentinel bit:  clog2(MAXQ) + clog2(MAXR) + 1 bits.
 *   SW_ORIGIN 2: origin = anti-diagonal index i + j:   clog2(MAXQ + MAXR) bits (sentinel = all ones).
 *     Exact because every traceback step lowers i + j by 1 or 2, so the path visits at most one cell per
 *     anti-diagonal; the origin is on the path, hence it is the unique visited cell with i + j == origin.
 */
// ceil(log2(X)) as a template (HLS rejects recursive constexpr functions)
template <int X> struct SwClog2 { static const int v = 1 + SwClog2<(X + 1) / 2>::v; };
template <> struct SwClog2<1> { static const int v = 0; };
#define sw_clog2(x) (SwClog2<(x)>::v)
#define SW_OI_BITS (sw_clog2(MAX_QUERY_LENGTH))
#define SW_OJ_BITS (sw_clog2(MAX_REFERENCE_LENGTH))
#if SW_ORIGIN == 1
#define SW_ORG_BITS (SW_OI_BITS + SW_OJ_BITS + 1)
#elif SW_ORIGIN == 2
#define SW_ORG_BITS (sw_clog2(MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH))
#else
#error "SW_ORIGIN must be 0, 1 (i,j) or 2 (anti-diagonal)"
#endif
typedef ap_uint<SW_ORG_BITS> org_t;
#define SW_ORG_SENTINEL ((org_t)((1ULL << SW_ORG_BITS) - 1))

struct score_vec_t {
    type_t v;  // N_LAYERS == 1 for local linear
    org_t o;   // origin of the best path ending here
    score_vec_t() {}
    score_vec_t(type_t x) : v(x), o(SW_ORG_SENTINEL) {}
    type_t &operator[](int) { return v; }
    const type_t &operator[](int) const { return v; }
};
#else
typedef hls::vector<type_t, N_LAYERS> score_vec_t;
#endif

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
#if SW_ORIGIN
    org_t org;  // origin of the maximum cell's path (traceback stop)
#endif
};

static_assert(MAX_QUERY_LENGTH % PE_NUM == 0, "MAX_QUERY_LENGTH must divide PE_NUM, compilation terminated!");

/**
 * @def CK_NUM
 * @brief Defines the number of chunks (CK) based on the maximum query length and the number of processing elements.
 */
#define CK_NUM (MAX_QUERY_LENGTH / PE_NUM)

// Determine the memory size for different banding strategy.
#if defined(BANDING)
#if BANDING == 0
#define BANDING_NAMESPACE Rectangular
#define TBMEM_SIZE (CK_NUM * (MAX_REFERENCE_LENGTH + PE_NUM - 1))
#define TB_CHUNK_WIDTH (MAX_REFERENCE_LENGTH + PE_NUM - 1)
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
