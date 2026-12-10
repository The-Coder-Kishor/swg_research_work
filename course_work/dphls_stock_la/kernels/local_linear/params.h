#pragma once
// DP-HLS local_linear params (copied from third_party/DP-HLS/compile_configs/local_linear/design/params.h;
// only change: LONG_TILE type widening, identical to dphls/kernels/global_linear/params.h).
// Variant switches (all default 0 = stock DP-HLS kernel):
//   SW_ORIGIN=1|2   (b) END-free pointers + origin tracking ((i,j) / anti-diagonal). Bit-exact with stock.
//   SW_RUNSCORE=1   (a) END-free pointers + running-score stop. Convention change: "0 wins ties".
//   SW_ZERO_WINS=1  reference for (a): stock kernel with END iff max <= 0.


#include <ap_int.h>
#include <ap_fixed.h>
#include <hls_vector.h>


#define ALIGN_TYPE LocalLinear
// dphls_local_fast: FAST_INIT for local alignment. Row -1 / column -1 are score 0 (and, with SW_ORIGIN, the sentinel
// origin: score_vec_t(type_t) constructor) instead of global linear's (k+1)*gap accumulators.
#define FAST_INIT_ZERO 1
#define N_LAYERS 1
#define LAYER_MAXIMIUM 0  // We need to indicate from which layer (main matrix) is the maximum score stored.

#define BANDING Rectangular

// Primitive Types
typedef ap_uint<2> char_t;  // Sequence Alphabet
#ifdef LONG_TILE
// Long tiles (L >= 1024): same widening as dphls/kernels/global_linear (16 integer bits, 32-bit indices).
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

struct Penalties {
    type_t mismatch;
    type_t match;
    type_t linear_gap;
};

enum TB_STATE {
    MM = 0
};

// Traceback pointer values
#define TB_END (tbp_t) 0b00
#define TB_LEFT (tbp_t) 0b01
#define TB_DIAG (tbp_t) 0b10
#define TB_UP (tbp_t) 0b11
