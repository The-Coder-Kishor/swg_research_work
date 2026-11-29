#ifndef PARAMS_H
#define PARAMS_H
// [dphls_swg_diff] local affine on the affine difference PE (notes/swg_diff/NOTES.md): ADIFF_LOCAL selects the
// local cell / boundary / max tracker in FAST_ADIFF; TB_RELOC pending states INSQ/DELQ as global_affine/params.h.
#define ADIFF_LOCAL 1
// csim gate alias: FAST_RELOC=1 == TB_RELOC=1 (the csim driver passes -DFAST_* to the variant only)
#if defined(FAST_RELOC) && !defined(TB_RELOC)
#define TB_RELOC FAST_RELOC
#endif
// DP-HLS local_affine (Smith-Waterman-Gotoh) params for dphls_local_affine_fast.
// Base: third_party/DP-HLS/compile_configs/local_affine/design/params.h (sizes from -D, as every DP-HLS compile).
// The kernel file is third_party/DP-HLS/kernels/local_affine/kernel_local_affine.cpp, unmodified
// (I/D extend = layer + extend; the compile_configs copy adds `open` instead, see notes/local_affine/RESULTS.md).
// Changes against upstream, all type/format only:
//   * LONG_TILE: the same widening as every L2048 tree (16 integer bits, 32-bit indices, NINF -30000).
//   * TB_TBP_BITS 4: tells tb_mem.h the pointer is affine (bits[1:0] H source, bit 2 I-extend, bit 3 D-extend),
//     so TB_SCHEME 1 (bin) stores 4 b/cell and TB_SCHEME 2 (r3) stores the H-source trits + 2 raw flag bits.
//     Stock never writes H source 0 (TB_PH): the `else if (max_value == write_score[1])` branch is always taken,
//     because write_score[1] = max_value one line above, so the PH branch is dead and only 12 pointer states occur.
//   * FAST_INIT_ZERO + FAST_INIT_{ROW,COL}_V: on-the-fly initial row/column vectors = InitializeScores' values.

#include <ap_int.h>
#include <ap_fixed.h>
#include <hls_vector.h>

#define BANDING Rectangular

#define ALIGN_TYPE LocalAffine
#define N_LAYERS 3
#define LAYER_MAXIMIUM 1  // We need to indicate from which layer (main matrix) is the maximum score stored.
#define TB_TBP_BITS 4

// FAST_INIT: kernels/local_affine/fast_init_hooks.h (this tree's fast.h uses the hook interface).

// Primitive Types
typedef ap_uint<2> char_t;  // Sequence Alphabet
#ifdef LONG_TILE
typedef ap_fixed<16, 16> type_t;
typedef int idx_t;
#else
typedef ap_fixed<16, 12> type_t;  // Scores Type <width, integer_width>
typedef short idx_t;  // Indexing Type, could be much less than 32. ap_uint<8>
#endif
typedef ap_uint<4> tbp_t;  // Traceback Pointer Type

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
#define DEBUG_OUTPUT_PATH "/home/yic033@AD.UCSD.EDU/DP-HLS-Debug/local_affine/"
#define DEBUG_FILENAME "debug_kernel"

#define TB_PH (tbp_t) 0b00
#define TB_LEFT (tbp_t) 0b01
#define TB_DIAG (tbp_t) 0b10
#define TB_UP (tbp_t) 0b11

#define TB_IMAT (tbp_t) 0b0100  // Insertion Matrix
#define TB_DMAT (tbp_t) 0b1000  // Deletion Matrix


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
    // TB_RELOC pending states (as dphls_affine_reloc): the gap state was left by a move; whether it continues is read
    // from the relocated flag of the cell moved into (nI for INSQ, nD for DELQ).
    INSQ = 4,
    DELQ = 5
};


#endif
