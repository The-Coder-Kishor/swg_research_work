// dphls_fast: fixed-cycle cuts (notes/fast/RESULTS.md). Every cut is behind its own flag; with no flag set the
// storage types below reduce to the original char_t[L] arrays and the kernel is the unmodified dphls kernel.
//   FAST_INIT   global-linear initial row/column scores computed on the fly (no Linspace init loops)
//   FAST_CHUNK  per-chunk setup without the 128-iteration loops: query stored as PE-wide words (one read per
//               chunk), predicate clears unrolled, column init scores consumed in the wavefront loop
//   FAST_TBOUT  =1: WriteTBP stops at the longest traceback path of the call (incl. the AL_END terminator)
//               =2: as 1, and writes 512-bit beats (64/N_B rows per beat, same byte layout as tbr_t[2L][N_B])
//               =3: as 2, but the traceback loop stores its path already packed (3-bit codes, 64/N_B per word), so
//                   the output beat is pure wiring (no 64-bank partition of the path buffer)
//   FAST_IO     querys/references are block-major (block j at bytes [j*L, (j+1)*L), one char per byte) and are
//               read as 512-bit beats (64 chars per cycle); requires L % 64 == 0
//   FAST_INST   one RTL module per block (a distinct AlignStaticBlock<b> wrapper per block index); needed with
//               FAST_TBOUT>=2, where HLS otherwise shared AlignStatic between blocks (blocks ran in series)
//   Diagnostic-only macros (default off, used by results/fast/probe): PROBE_NOPART, PROBE_W0 (FAST_TBOUT>=2 block-
//   sharing probes), FAST_TB3_GUARD (guarded variant of the FAST_TBOUT=3 packing; same output).
//   FAST_TRIPCOUNT  report-only loop_tripcount pragmas (full L x L pairs) so csynth gives a total latency
#ifndef DP_HLS_FAST_H
#define DP_HLS_FAST_H

#include <ap_int.h>

// dphls_local_affine_fast: FAST_INIT with FAST_INIT_ZERO uses these constant row -1 / column -1 score vectors.
// Default (local linear): score 0 (and, with SW_ORIGIN, the sentinel origin). Local affine overrides them in its
// params.h with the stock InitializeScores values (row {I=0, H=0, D=NINF}, column {I=NINF, H=0, D=0}).
#ifndef FAST_INIT_ROW_V
#define FAST_INIT_ROW_V score_vec_t((type_t)0)
#endif
#ifndef FAST_INIT_COL_V
#define FAST_INIT_COL_V score_vec_t((type_t)0)
#endif

#define FAST_BEAT_BITS 512
#define FAST_BEAT_BYTES (FAST_BEAT_BITS / 8)
#define FAST_IO_CPB FAST_BEAT_BYTES  // chars per input beat (one byte per char)

// Per-block query/reference storage: ap_uint<2*W>[L/W] (W chars per word). W == 1 is char_t[L] (unchanged).
#if defined(FAST_CHUNK)
#define QRY_W PE_NUM
#elif defined(FAST_IO)
#define QRY_W FAST_IO_CPB
#else
#define QRY_W 1
#endif
#ifdef FAST_IO
#define REF_W FAST_IO_CPB
#else
#define REF_W 1
#endif
#define QRY_WORDS (MAX_QUERY_LENGTH / QRY_W)
#define REF_WORDS (MAX_REFERENCE_LENGTH / REF_W)
typedef ap_uint<2 * QRY_W> qry_word_t;
typedef ap_uint<2 * REF_W> ref_word_t;
typedef qry_word_t qry_store_t[QRY_WORDS];
typedef ref_word_t ref_store_t[REF_WORDS];
static_assert(MAX_QUERY_LENGTH % QRY_W == 0, "FAST: L must be a multiple of the query word size");
static_assert(MAX_REFERENCE_LENGTH % REF_W == 0, "FAST: L must be a multiple of the reference word size (64 with FAST_IO)");

template <int W, int N>
inline ap_uint<2> FastCharAt(const ap_uint<2 * W> (&a)[N], int i)
{
#pragma HLS inline
    if (W == 1) return a[i];
    const int w = i / W, o = i % W;
    return a[w].range(2 * o + 1, 2 * o);
}

#ifdef FAST_IO
#define FAST_QBEATS (MAX_QUERY_LENGTH / FAST_IO_CPB)       // beats per block
#define FAST_RBEATS (MAX_REFERENCE_LENGTH / FAST_IO_CPB)
#endif

#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
#define FAST_TB_ROWS_PER_BEAT (FAST_BEAT_BYTES / N_BLOCKS)
#define FAST_TB_BEATS ((MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) / FAST_TB_ROWS_PER_BEAT)
static_assert(FAST_BEAT_BYTES % N_BLOCKS == 0, "FAST_TBOUT=2 needs N_BLOCKS to divide 64");
static_assert((MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) % (FAST_BEAT_BYTES / N_BLOCKS) == 0, "FAST_TBOUT=2: 2L % rows-per-beat");
#endif
#if defined(FAST_TBOUT) && FAST_TBOUT == 3
typedef ap_uint<3 * FAST_TB_ROWS_PER_BEAT> tbo_word_t;  // FAST_TB_ROWS_PER_BEAT 3-bit path codes of one block
typedef tbo_word_t tb_out_t[FAST_TB_BEATS];
static_assert((FAST_TB_ROWS_PER_BEAT & (FAST_TB_ROWS_PER_BEAT - 1)) == 0, "FAST_TBOUT=3: N_BLOCKS must be a power of two");
#else
typedef tbr_t tb_out_t[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH];
#endif

// FAST_TRIPCOUNT: traceback steps per alignment used for the report (mean path of full L x L random pairs is
// ~1.35 L: 2,764 at L2048). Report-only.
#ifndef FAST_TB_TRIP
#define FAST_TB_TRIP (MAX_QUERY_LENGTH * 27 / 20)
#endif

#endif
