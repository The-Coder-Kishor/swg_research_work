#ifndef SEQ_ALIGN_MULTIPLE_H
#define SEQ_ALIGN_MULTIPLE_H

#include "dp_hls_common.h"
#include "ap_int.h"
#include "ap_fixed.h"
#include <hls_stream.h>

#ifdef CMAKEDEBUG
#include "debug.h"
#endif

using namespace hls;

// dphls_short4_clk SHORT_AXIW_WIDE (notes/nws_clk/NOTES.md): tb_is / tb_js are written as whole 512-bit beats (32 x 16 b,
// the same byte layout as the idx_t arrays) in chunks of SHORT_LKA batches (SHORT_LKA * N_BLOCKS a multiple of 32), so
// the last chunk may write up to one chunk past n_kb * N_BLOCKS entries (inside the host's 4 KB-aligned slot).
#ifndef SHORT_AXIW_WIDE
#define SHORT_AXIW_WIDE 1
#endif
#define SHORT_LKA (((8 * N_BLOCKS) % 32 == 0) ? 8 : (32 / N_BLOCKS))
#define SHORT_BPC (SHORT_LKA * N_BLOCKS / 32)
#define SHORT_TBW_BEATS (((FAST_KBM + SHORT_LKA - 1) / SHORT_LKA) * SHORT_BPC)
// dphls_short4_io (notes/pcie_io/NOTES.md): packed PCIe formats, default on (=0 gives dphls_short4_clk exactly).
// SHORT_PK_IN: query / reference bases at 2 bits (base n of a batch's block-major sequence, n = pair * L + x, at bit 2n of
//   the batch's beat train; 256 bases per beat; a batch takes ceil(N_BLOCKS * L / 256) beats). Was 1 byte per base.
// SHORT_PK_OUT: path codes at 2 bits (codes 1..3, 0 past the path = the terminator). Path word w (codes 32w .. 32w+31,
//   code k at bits 2 (k % 32)) of pair j is 64-bit word g = w * N_BLOCKS + j of the batch's beat train;
//   N_BLOCKS * (Lq + Lr) / 256 beats per batch. Was 1 byte per code. Host / testbench side: include/pk_fmt.h.
#ifndef SHORT_PK_IN
#define SHORT_PK_IN 1
#endif
#ifndef SHORT_PK_OUT
#define SHORT_PK_OUT 1
#endif
#if SHORT_PK_IN
#define SHORT_QIN ((N_BLOCKS * MAX_QUERY_LENGTH + 255) / 256)
#define SHORT_RIN ((N_BLOCKS * MAX_REFERENCE_LENGTH + 255) / 256)
#else
#define SHORT_QIN N_BLOCKS * FAST_QBEATS
#define SHORT_RIN N_BLOCKS * FAST_RBEATS
#endif
#if SHORT_PK_OUT
#define SHORT_TBB (N_BLOCKS * (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) / 256)
#else
#define SHORT_TBB FAST_TB_BEATS
#endif

extern "C" {
	/**
	 * @brief Static kernel performing multiple pairwise sequence alignment. 
	 * The specific number of sequences is defined by N_BLOCKS. Once compiled to 
	 * kernel, the number of alignments cannot be changed without re-compiling. 
	 * 
	 */
	void seq_align_multiple_static(
#ifdef FAST_IO
		const ap_uint<FAST_BEAT_BITS> (&querys)[FAST_KBM * SHORT_QIN],
		const ap_uint<FAST_BEAT_BITS> (&references)[FAST_KBM * SHORT_RIN],
#else
		char_t (&querys)[MAX_QUERY_LENGTH][N_BLOCKS],
		char_t (&references)[MAX_REFERENCE_LENGTH][N_BLOCKS],
#endif
		idx_t (&query_lengths)[FAST_KBM * N_BLOCKS],
		idx_t (&reference_lengths)[FAST_KBM * N_BLOCKS],
		const Penalties (&penalties)[FAST_KBM * N_BLOCKS],
#ifdef LOCAL_TRANSITION_MATRIX
		const type_t (&transitions)[TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
#if SHORT_AXIW_WIDE
		ap_uint<512> (&tb_is)[SHORT_TBW_BEATS], ap_uint<512> (&tb_js)[SHORT_TBW_BEATS]
#else
		idx_t (&tb_is)[FAST_KBM * N_BLOCKS], idx_t (&tb_js)[FAST_KBM * N_BLOCKS]
#endif
#ifndef NO_TRACEBACK
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
		, ap_uint<FAST_BEAT_BITS> (&tb_streams)[FAST_KBM * SHORT_TBB]
#else
		, tbr_t (&tb_streams)[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH][N_BLOCKS]
#endif
#endif
#ifdef SCORED
		, type_t (&scores)[N_BLOCKS]
#endif
#ifdef CMAKEDEBUG
		, Container (&debugger)[N_BLOCKS]
#endif
#ifdef FAST_KB
		, int n_kb
#endif
		);

	// Have maximum input length of 2048 for 2 bit inputs. 
	// void seq_align_multiple_dynamic(
	// 	stream<ArrayPack<char_t, MAX_QUERY_LENGTH>> &querys,
	// 	stream<ArrayPack<char_t, MAX_REFERENCE_LENGTH>> &references,
	// 	stream<idx_t> &query_lengths,
	// 	stream<idx_t> &reference_lengths,
	// 	stream<tbp_t> &tb_streams);
	
}

#endif
