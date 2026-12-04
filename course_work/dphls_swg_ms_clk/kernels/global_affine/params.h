#ifndef PARAMS_H
#define PARAMS_H
// csim gate alias: FAST_RELOC=1 == TB_RELOC=1 (csim_affine_fast2.sh passes -DFAST_* to the variant only)
#if defined(FAST_RELOC) && !defined(TB_RELOC)
#define TB_RELOC FAST_RELOC
#endif

#include <ap_fixed.h>
#include <hls_vector.h>

#define BANDING Rectangular

#define ALIGN_TYPE GlobalAffine
#define N_LAYERS 3
#define LAYER_MAXIMIUM 1  // We need to indicate from which layer (main matrix) is the maximum score stored.

// Primitive Types
typedef ap_uint<2> char_t;  // Sequence Alphabet
#ifdef LONG_TILE
// Long tiles (L >= 1024), same convention as dphls/kernels/global_linear: integer 16-bit scores (no wrap up to
// |score| ~ 32k) and 32-bit indices (TBMEM_SIZE = (L/PE)*(L+PE-1) exceeds a short at L=2048). All TB schemes.
typedef ap_fixed<16, 16> type_t;
typedef int idx_t;
#else
typedef ap_fixed<16, 14> type_t;  // Scores Type <width, integer_width>
typedef short idx_t;  // Indexing Type, could be much less than 32. ap_uint<8>
#endif
typedef ap_uint<4> tbp_t;  // Traceback Pointer Type
// [ternary-packing study] 4-bit pointer: bits[1:0] = H source (1 LEFT, 2 DIAG, 3 UP; 0 never produced),
// bit 2 = I (insert) extend flag, bit 3 = D (delete) extend flag. tb_mem.h uses this to select the affine layouts.
#define TB_TBP_BITS 4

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
    type_t open;
    type_t extend;
    type_t mismatch;
    type_t match;
    type_t linear_gap;
};

enum TB_STATE {
    MM = 0,   // Match/Mismatch
    INS = 1,  // Insertion
    DEL = 2,  // Deletion
    END = 3,  // End
    // [dphls_affine_reloc] TB_RELOC pending states: the gap state was left by a move; whether it continues is read
    // from the relocated flag of the cell moved into (nI for INSQ, nD for DELQ).
    INSQ = 4,
    DELQ = 5
};

#define ZERO_CHAR (char_t(0))
#define zero_fp ((type_t)0)

// Define Traceback Pointer Navigation Direction
#define TB_PH (tbp_t) 0b0000
#define TB_LEFT (tbp_t) 0b0001
#define TB_DIAG (tbp_t) 0b0010
#define TB_UP (tbp_t) 0b0011

// Define Traceback Pointer Navigation Matrix
#define TB_IMAT (tbp_t) 0b0100  // Insertion Matrix
#define TB_DMAT (tbp_t) 0b1000  // Deletion Matrix

#endif