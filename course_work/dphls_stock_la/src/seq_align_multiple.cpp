#include <hls_stream.h>
#include <ap_int.h>

#ifndef VPP_CLI
#include "../include/seq_align_multiple.h"
#include "../include/PE.h"
#include "../include/align.h"
#else

#include "seq_align_multiple.h"
#include "PE.h"
#include "align.h"

#endif

#ifdef CMAKEDEBUG

#include <iostream>
#include <stdio.h>
#include <math.h>
#include <cstdlib>
#include "debug.h"

#endif

// #define DP_HLS_UNROLLED

using namespace hls;

#ifdef FAST_INST
// dphls_fast FAST_INST: with FAST_TBOUT>=2, HLS shared AlignStatic instances between the blocks of the unrolled
// block loop (blocks then run in series: 2 instances for 4 blocks at PE128 NB4, 1 for 2 at NB2 FAST_TBOUT=2).
// Calling a distinct wrapper per block index makes every block its own module, so they cannot be shared.
#if !defined(FAST_TBOUT) || defined(NO_TRACEBACK) || defined(SCORED) || defined(LOCAL_TRANSITION_MATRIX) || defined(CMAKEDEBUG)
#error "FAST_INST supports the global-linear FAST_TBOUT configuration only"
#endif
template <int B>
void AlignStaticBlock(const qry_store_t &q, const ref_store_t &r, const idx_t ql, const idx_t rl, const Penalties &pen,
					  idx_t &ti, idx_t &tj, tb_out_t &tb, idx_t &tl)
{
#pragma HLS inline off
	Align::BANDING_NAMESPACE::AlignStatic(q, r, ql, rl, pen, ti, tj, tb, tl);
}
template <int NB>
void FastBlocks(qry_store_t (&q)[N_BLOCKS], ref_store_t (&r)[N_BLOCKS], idx_t (&ql)[N_BLOCKS], idx_t (&rl)[N_BLOCKS],
				Penalties (&pen)[N_BLOCKS], idx_t (&ti)[N_BLOCKS], idx_t (&tj)[N_BLOCKS], tb_out_t (&tb)[N_BLOCKS],
				idx_t (&tl)[N_BLOCKS])
{
#pragma HLS inline
	FastBlocks<NB - 1>(q, r, ql, rl, pen, ti, tj, tb, tl);
	AlignStaticBlock<NB - 1>(q[NB - 1], r[NB - 1], ql[NB - 1], rl[NB - 1], pen[NB - 1], ti[NB - 1], tj[NB - 1], tb[NB - 1], tl[NB - 1]);
}
template <>
void FastBlocks<0>(qry_store_t (&)[N_BLOCKS], ref_store_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS],
				   Penalties (&)[N_BLOCKS], idx_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS], tb_out_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS])
{
#pragma HLS inline
}
#endif

/*
 IMPORTANT: the indexing of the shift register is shift from smaller index to larger index.
 */
extern "C"
{

	void seq_align_multiple_static(
#ifdef FAST_IO
		const ap_uint<FAST_BEAT_BITS> (&querys)[N_BLOCKS * FAST_QBEATS],
		const ap_uint<FAST_BEAT_BITS> (&references)[N_BLOCKS * FAST_RBEATS],
#else
		char_t (&querys)[MAX_QUERY_LENGTH][N_BLOCKS],
		char_t (&references)[MAX_REFERENCE_LENGTH][N_BLOCKS],
#endif
		idx_t (&query_lengths)[N_BLOCKS],
		idx_t (&reference_lengths)[N_BLOCKS],
		const Penalties (&penalties)[N_BLOCKS],
#ifdef LOCAL_TRANSITION_MATRIX
		const type_t (&transitions)[TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
		idx_t (&tb_is)[N_BLOCKS], idx_t (&tb_js)[N_BLOCKS]
#ifndef NO_TRACEBACK
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
		, ap_uint<FAST_BEAT_BITS> (&tb_streams)[FAST_TB_BEATS]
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
	){
#ifdef U50_BUNDLES
		// depth = element counts; used only by C/RTL co-simulation (without it cosim truncated tb_streams).
#ifdef FAST_IO
		const int PRAGMA_QRY_DEPTH = FAST_QBEATS * N_BLOCKS;
		const int PRAGMA_REF_DEPTH = FAST_RBEATS * N_BLOCKS;
#else
		const int PRAGMA_QRY_DEPTH = MAX_QUERY_LENGTH * N_BLOCKS;
		const int PRAGMA_REF_DEPTH = MAX_REFERENCE_LENGTH * N_BLOCKS;
#endif
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
		const int PRAGMA_TB_DEPTH = FAST_TB_BEATS;
#else
		const int PRAGMA_TB_DEPTH = (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) * N_BLOCKS;
#endif
		// U50 port: explicit m_axi bundles so inputs, small metadata and traceback output can be
		// mapped to separate HBM pseudo-channels (F1 build used the single default bundle on DDR).
#pragma HLS INTERFACE m_axi port = querys bundle = gmem0 offset = slave depth = PRAGMA_QRY_DEPTH
#pragma HLS INTERFACE m_axi port = references bundle = gmem0 offset = slave depth = PRAGMA_REF_DEPTH
#pragma HLS INTERFACE m_axi port = query_lengths bundle = gmem1 offset = slave depth = PRAGMA_N_BLOCKS
#pragma HLS INTERFACE m_axi port = reference_lengths bundle = gmem1 offset = slave depth = PRAGMA_N_BLOCKS
#pragma HLS INTERFACE m_axi port = penalties bundle = gmem1 offset = slave depth = PRAGMA_N_BLOCKS
#pragma HLS INTERFACE m_axi port = tb_is bundle = gmem2 offset = slave depth = PRAGMA_N_BLOCKS
#pragma HLS INTERFACE m_axi port = tb_js bundle = gmem2 offset = slave depth = PRAGMA_N_BLOCKS
#ifndef NO_TRACEBACK
#ifdef TB_OUT_NO_WIDEN
#pragma HLS INTERFACE m_axi port = tb_streams bundle = gmem2 offset = slave depth = PRAGMA_TB_DEPTH max_widen_bitwidth = 8
#else
#pragma HLS INTERFACE m_axi port = tb_streams bundle = gmem2 offset = slave depth = PRAGMA_TB_DEPTH
#endif
#endif
#endif
		// Initialize local buffer to copy the input data
		// (dphls_fast: qry_store_t/ref_store_t are char_t[L] unless FAST_CHUNK/FAST_IO pack them into words)
		qry_store_t querys_b[N_BLOCKS];
		ref_store_t references_b[N_BLOCKS];
		idx_t query_lengths_b[N_BLOCKS];
		idx_t reference_lengths_b[N_BLOCKS];
		Penalties penalties_b[N_BLOCKS];
		idx_t tb_is_b[N_BLOCKS];
		idx_t tb_js_b[N_BLOCKS];
#ifndef NO_TRACEBACK
		tb_out_t tb_streams_b[N_BLOCKS];  // tbr_t[2L] per block (packed tbo_word_t[] with FAST_TBOUT=3)
#ifdef FAST_TBOUT
		idx_t tb_len_b[N_BLOCKS];
#pragma HLS array_partition variable = tb_len_b type = complete dim = 1
#endif
#endif
#ifdef SCORED
		type_t scores_b[N_BLOCKS];
#endif
#ifdef LOCAL_TRANSITION_MATRIX
		type_t transitions_block[N_BLOCKS][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE];
#endif

		// Attempted to use URAM but it didn't work.
		// #pragma HLS bind_storage variable = tb_streams_b type = fifo impl = uram
		// #pragma HLS bind_storage variable = querys_b type = ram_1p impl = uram
		// #pragma HLS bind_storage variable = references_b type = ram_1p impl = uram

#pragma HLS array_partition variable = querys_b type = complete dim = 1
#pragma HLS array_partition variable = references_b type = complete dim = 1
#pragma HLS array_partition variable = query_lengths_b type = complete dim = 1
#pragma HLS array_partition variable = reference_lengths_b type = complete dim = 1
#pragma HLS array_partition variable = penalties_b type = complete dim = 1
#pragma HLS array_partition variable = tb_is_b type = complete dim = 1
#pragma HLS array_partition variable = tb_js_b type = complete dim = 1

#ifndef NO_TRACEBACK
#pragma HLS array_partition variable = tb_streams_b type = complete dim = 1
#if defined(FAST_TBOUT) && FAST_TBOUT == 2
		// one 512-bit output beat per cycle needs FAST_TB_ROWS_PER_BEAT entries of every block per cycle
		const int PRAGMA_TB_RPB = FAST_TB_ROWS_PER_BEAT;
#ifndef PROBE_NOPART
#pragma HLS array_partition variable = tb_streams_b type = cyclic factor = PRAGMA_TB_RPB dim = 2
#endif
#endif
#endif

#ifdef SCORED
#pragma HLS array_partition variable = scores_b type = complete dim = 1
#endif

#ifdef LOCAL_TRANSITION_MATRIX
#pragma HLS array_partition variable = transitions_block type = complete dim = 1
#endif


		// F1 doesn't support axis on the top level. But for other FPGA it might be more optimized.
		// #pragma HLS interface mode = axis port = querys_b
		// #pragma HLS interface mode = axis port = references_b
		// #pragma HLS interface mode = axis port = query_lengths_b
		// #pragma HLS interface mode = axis port = reference_lengths_b
		// #pragma HLS interface mode = axis port = penalties_b
		// #pragma HLS interface mode = axis port = tb_is_b
		// #pragma HLS interface mode = axis port = tb_js_b
		// #pragma HLS interface mode = axis port = tb_streams_b

#if defined(FAST_IO)
		// Block-major input, 64 chars (bytes) per 512-bit beat: N_B * L / 64 beats per array.
	CopyQuerys:
		for (int j = 0; j < N_BLOCKS; j++)
		{
			qry_word_t qacc = 0;
			for (int k = 0; k < FAST_QBEATS; k++)
			{
#pragma HLS PIPELINE II = 1
				const ap_uint<FAST_BEAT_BITS> beat = querys[j * FAST_QBEATS + k];
				ap_uint<2 * FAST_IO_CPB> cw;
				for (int c = 0; c < FAST_IO_CPB; c++)
				{
#pragma HLS unroll
					cw.range(2 * c + 1, 2 * c) = beat.range(8 * c + 1, 8 * c);
				}
#if QRY_W == FAST_IO_CPB
				querys_b[j][k] = cw;
#elif QRY_W > FAST_IO_CPB
				// QRY_W / 64 beats per word; shift each beat in from the top so char 0 ends in the low bits
				qacc = (cw, qacc(2 * QRY_W - 1, 2 * FAST_IO_CPB));
				if (k % (QRY_W / FAST_IO_CPB) == QRY_W / FAST_IO_CPB - 1) querys_b[j][k / (QRY_W / FAST_IO_CPB)] = qacc;
#else
				for (int u = 0; u < FAST_IO_CPB / QRY_W; u++)
				{
					querys_b[j][k * (FAST_IO_CPB / QRY_W) + u] = cw.range(2 * QRY_W * (u + 1) - 1, 2 * QRY_W * u);
				}
#endif
			}
		}

	CopyReferences:
		for (int j = 0; j < N_BLOCKS; j++)
		{
			for (int k = 0; k < FAST_RBEATS; k++)
			{
#pragma HLS PIPELINE II = 1
				const ap_uint<FAST_BEAT_BITS> beat = references[j * FAST_RBEATS + k];
				ref_word_t cw;
				for (int c = 0; c < FAST_IO_CPB; c++)
				{
#pragma HLS unroll
					cw.range(2 * c + 1, 2 * c) = beat.range(8 * c + 1, 8 * c);
				}
				references_b[j][k] = cw;
			}
		}
#else
#if QRY_W > 1
		// FAST_CHUNK with the original [L][N_B] row layout: assemble PE-char query words (one word write per
		// block every PE_NUM rows).
		qry_word_t qacc[N_BLOCKS];
#pragma HLS array_partition variable = qacc type = complete
		for (int j = 0; j < N_BLOCKS; j++)
		{
#pragma HLS unroll
			qacc[j] = 0;
		}
	CopyQuerys:
		for (idx_t i = 0; i < MAX_QUERY_LENGTH; i++)
		{
#pragma HLS PIPELINE II = 1
			for (idx_t j = 0; j < N_BLOCKS; j++)
			{
				qacc[j] = (querys[i][j], qacc[j](2 * QRY_W - 1, 2));
				if (i % QRY_W == QRY_W - 1) querys_b[j][i / QRY_W] = qacc[j];
			}
		}
#else
	CopyQuerys:
		for (idx_t i = 0; i < MAX_QUERY_LENGTH; i++)
		{
#pragma HLS PIPELINE II = 1
			for (idx_t j = 0; j < N_BLOCKS; j++)
			{
				querys_b[j][i] = querys[i][j];
			}
		}
#endif

	CopyReferences:
		for (idx_t i = 0; i < MAX_REFERENCE_LENGTH; i++)
		{
#pragma HLS PIPELINE II = 1
			for (idx_t j = 0; j < N_BLOCKS; j++)
			{
				references_b[j][i] = references[i][j];
			}
		}
#endif

	ReadQueryLengths:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			query_lengths_b[i] = query_lengths[i];
		}

	ReadReferenceLengths:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			reference_lengths_b[i] = reference_lengths[i];
		}

	ReadPenalties:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			penalties_b[i] = penalties[i];
		}

#ifdef LOCAL_TRANSITION_MATRIX
	// broadcast the local transitions to each block
	for (idx_t i = 0; i < TRANSITION_MATRIX_SIZE; i++)
	{
		for (idx_t j = 0; j < TRANSITION_MATRIX_SIZE; j++)
		{
			for (idx_t k = 0; k < N_BLOCKS; k++)
			{
#pragma HLS unroll
				transitions_block[k][i][j] = transitions[i][j];
			}
		}
	}
#endif

#ifdef FAST_INST
		// one distinct module per block (see FastBlocks above): HLS cannot share AlignStatic between blocks
		FastBlocks<N_BLOCKS>(querys_b, references_b, query_lengths_b, reference_lengths_b, penalties_b,
							 tb_is_b, tb_js_b, tb_streams_b, tb_len_b);
#else
		for (int i = 0; i < N_BLOCKS; i++)
		{
#pragma HLS unroll
#ifdef CMAKEDEBUG
			cout << "Aligning Block " << i << endl;
#endif
			Align::BANDING_NAMESPACE::AlignStatic(
				querys_b[i],
				references_b[i],
				query_lengths_b[i],
				reference_lengths_b[i],
				penalties_b[i],
#ifdef LOCAL_TRANSITION_MATRIX
				transitions_block[i],	
#endif
				tb_is_b[i], tb_js_b[i]
#ifndef NO_TRACEBACK
				, tb_streams_b[i]
#ifdef FAST_TBOUT
				, tb_len_b[i]
#endif
#endif
#ifdef SCORED
				, scores_b[i]
#endif
#ifdef CMAKEDEBUG
				, debugger[i]
#endif
			);
		}
#endif

#ifndef NO_TRACEBACK
#ifdef FAST_TBOUT
		// Only rows [0, max_j tb_len_b[j]) can hold path entries (each block's path ends with AL_END at
		// tb_len-1); rows past it were stale in the original kernel too and the host stops at AL_END.
		idx_t tb_rows = 0;
		for (int j = 0; j < N_BLOCKS; j++)
		{
#pragma HLS unroll
			tb_rows = tb_len_b[j] > tb_rows ? tb_len_b[j] : tb_rows;
		}
#if FAST_TBOUT >= 2
		const idx_t tb_beats = (tb_rows + FAST_TB_ROWS_PER_BEAT - 1) / FAST_TB_ROWS_PER_BEAT;
	WriteTBP:
		for (idx_t k = 0; k < tb_beats; k++)
		{
#pragma HLS PIPELINE II = 1
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = (FAST_TB_TRIP + FAST_TB_ROWS_PER_BEAT) / FAST_TB_ROWS_PER_BEAT max = (FAST_TB_TRIP + FAST_TB_ROWS_PER_BEAT) / FAST_TB_ROWS_PER_BEAT
#else
#pragma HLS loop_tripcount min = 1 max = FAST_TB_BEATS
#endif
			ap_uint<FAST_BEAT_BITS> beat = 0;
			for (int u = 0; u < FAST_TB_ROWS_PER_BEAT; u++)
			{
#pragma HLS unroll
				for (int j = 0; j < N_BLOCKS; j++)
				{
#pragma HLS unroll
					// byte (row * N_B + block) of the flat [2L][N_B] byte array, as in the original layout
#if FAST_TBOUT == 3
#ifdef PROBE_W0
					beat.range(8 * (u * N_BLOCKS + j) + 7, 8 * (u * N_BLOCKS + j)) = (ap_uint<8>)tb_streams_b[0][k].range(3 * u + 2, 3 * u);
#else
					beat.range(8 * (u * N_BLOCKS + j) + 7, 8 * (u * N_BLOCKS + j)) = (ap_uint<8>)tb_streams_b[j][k].range(3 * u + 2, 3 * u);
#endif
#else
					beat.range(8 * (u * N_BLOCKS + j) + 7, 8 * (u * N_BLOCKS + j)) = (ap_uint<8>)tb_streams_b[j][k * FAST_TB_ROWS_PER_BEAT + u];
#endif
				}
			}
			tb_streams[k] = beat;
		}
#else
	WriteTBP:
		for (idx_t i = 0; i < tb_rows; i++)
		{
#pragma HLS PIPELINE II = 1
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP + 1 max = FAST_TB_TRIP + 1
#else
#pragma HLS loop_tripcount min = 1 max = MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH
#endif
			for (idx_t j = 0; j < N_BLOCKS; j++)
			{
				tb_streams[i][j] = tb_streams_b[j][i];
			}
		}
#endif
#else
	WriteTBP:
		for (idx_t i = 0; i < MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH; i++)
		{
#pragma HLS PIPELINE II = 1
			for (idx_t j = 0; j < N_BLOCKS; j++)
			{
				tb_streams[i][j] = tb_streams_b[j][i];
			}
		}
#endif
#endif

	ExtractTracebackCoordinate:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			tb_is[i] = tb_is_b[i];
			tb_js[i] = tb_js_b[i];
		}

#ifdef SCORED
	ExtractAlignmentScores:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			scores[i] = scores_b[i];
		}	
#endif

	}
}
