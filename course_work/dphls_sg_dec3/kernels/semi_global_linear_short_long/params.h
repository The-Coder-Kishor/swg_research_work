// dphls_semiglobal_fast (2026-10-19): dphls_fast/kernels/global_linear/params.h with ALIGN_TYPE =
// SemiGlobalLinearShortLong, the upstream TB_* values and FAST_INIT_ROWZERO (below).
#pragma once


#include <ap_int.h>
#include <ap_fixed.h>
#include <hls_vector.h>


#define ALIGN_TYPE SemiGlobalLinearShortLong
#define N_LAYERS 1
#define LAYER_MAXIMIUM 0  // We need to indicate from which layer (main matrix) is the maximum score stored.

// if user decides to use banding
#define BANDING Rectangular

// Primitive Types
typedef ap_uint<2> char_t;  // Sequence Alphabet
#ifdef LONG_TILE
// Long tiles (L >= 1024): integer scores with 16 integer bits (|score| <= 2L for match=2 / gap=-1, no wrap up to
// L ~ 8k) and 32-bit indices (TBMEM_SIZE = (L/PE)*(L+PE-1) exceeds a short at L=2048). Same for every TB scheme.
typedef ap_fixed<16, 16> type_t;
typedef int idx_t;
#else
typedef ap_fixed<16, 12> type_t;  // Scores Type <width, integer_width>
typedef short idx_t;  // Indexing Type, could be much less than 32. ap_uint<8>
#endif
typedef ap_uint<2> tbp_t;  // Traceback Pointer Type

// Define Zero Value
#define zero_fp ((type_t)0)
#define ZERO_CHAR (char_t(0))

// Defien upper and lower bound for score type, aka type_t
#ifdef LONG_TILE
#define INF 30000
#define NINF -30000
#else
#define INF 1024
#define NINF -1024
#endif

// Legacy Debugger Configuration
#define DEBUG_OUTPUT_PATH "/home/yic033@AD.UCSD.EDU/DP-HLS-Debug/global_affine/"
#define DEBUG_FILENAME "debug_kernel"

struct Penalties {
    type_t mismatch;
    type_t match;
    type_t linear_gap;
};

enum TB_STATE {
    MM = 0,   // Match/Mismatch
    INS = 1,  // Insertion
    DEL = 2,  // Deletion
    END = 3   // End
};

// Traceback pointer values (verbatim from third_party/DP-HLS/kernels/semi_global_linear_short_long/params.h).
#define TB_PH (tbp_t) 0b00
#define TB_LEFT (tbp_t) 0b01
#define TB_DIAG (tbp_t) 0b10
#define TB_UP (tbp_t) 0b11

// Semi-global (short-long, read vs reference): the initial row (row -1, indexed by reference position) is 0 and the
// initial column (column -1, query position i) is (i+1)*gap. With FAST_INIT the framework computes the column on the
// fly with the global-linear accumulator and, because of this define, uses 0 for chunk 0's row (dphls_semiglobal_fast
// src/align.cpp). Without FAST_INIT the kernel's InitializeScores does it, as upstream.
#define FAST_INIT_ROWZERO 1
