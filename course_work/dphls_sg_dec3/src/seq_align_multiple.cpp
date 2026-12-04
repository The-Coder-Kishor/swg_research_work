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
#ifdef FAST_CHASE
#include <cstdio>
#include <cstdlib>
#include "tb_win.h"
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

#ifdef FAST_CHASE
// FAST_CHASE (notes/chase/NOTES.md): one call of n_kb batches runs n_kb + 1 steps. In step kb every block runs, as one
// dataflow region, the fill of batch kb (do_fill = kb < n_kb) and the traceback of batch kb - 1 (do_tb = kb > 0) on the
// same store, owned by TbOwner. The traceback start of batch kb (from its fill) is carried to step kb + 1 by the caller.
#if !defined(FAST_KB) || !defined(FAST_INST) || !defined(FAST_IO) || FAST_TBOUT != 3 || defined(FAST_IOOV) || defined(FAST_DBUF)
#error "FAST_CHASE needs FAST_KB, FAST_INST, FAST_IO, FAST_TBOUT=3 (not FAST_IOOV / FAST_DBUF)"
#endif
#ifndef CHASE_WQ_DEPTH
#define CHASE_WQ_DEPTH 4
#endif
template <int B>
void AlignChaseBlock(const qry_store_t &q, const ref_store_t &r, const idx_t ql, const idx_t rl, const Penalties &pen,
					 const bool do_fill, const bool do_tb, const bool par, chase_mem_t &store,
					 const int c_ck, const int c_pe, const int c_col, const idx_t c_ti, const idx_t c_tj,
					 int &n_ck, int &n_pe, int &n_col, idx_t &n_ti, idx_t &n_tj, tb_out_t &tb, idx_t &tl)
{
#pragma HLS inline off
#pragma HLS dataflow
	hls::stream<chase_w_t> wq("chase_wq");
	hls::stream<TbWin::req_t> req("tbwin_req");
	hls::stream<TbWin::pkt_t> words("tbwin_words");
	hls::stream<ap_uint<1>> ret("chase_ret");
#pragma HLS stream variable = wq depth = CHASE_WQ_DEPTH
#ifdef CHASE_SPLIT
#ifndef CHASE_DQ_DEPTH
#define CHASE_DQ_DEPTH 2
#endif
	chase_d_t dq("chase_dq");
#pragma HLS stream variable = dq depth = CHASE_DQ_DEPTH
#ifdef CHASE_GRANT
	hls::stream<ap_uint<1>> gq("chase_gq");
#pragma HLS stream variable = gq depth = 2
#endif
#ifdef CHASE_DQ_LUTRAM
#pragma HLS bind_storage variable = dq type = fifo impl = lutram
#endif
#endif
#pragma HLS stream variable = req depth = 2
#pragma HLS stream variable = words depth = TBWIN_DEPTH
#pragma HLS stream variable = ret depth = TBWIN_DEPTH
#ifdef TBWIN_SRL
#pragma HLS bind_storage variable = words type = fifo impl = srl
#endif
#ifdef CHASE_WORDS_BRAM
	// CHASE_WORDS_BRAM (notes/chase2): the 1,027-b packet FIFO in BRAM (was ~600 LUTRAM + 1k FF per block); use with a
	// deeper TBWIN_DEPTH (= credits) to cover the longer BRAM-FIFO round trip
#pragma HLS bind_storage variable = words type = fifo impl = bram
#endif
	Align::Rectangular::AlignFillChase(q, r, ql, rl, pen, do_fill, wq CHASE_DQ CHASE_GQ, n_ck, n_pe, n_col, n_ti, n_tj);
#ifdef __SYNTHESIS__
	TbWin::TbOwner(store, wq CHASE_DQ CHASE_GQ, req, words, ret, par, do_tb);
#else
	TbWin::g_csim_own.mem = &store;
	TbWin::g_csim_own.wq = &wq;
#ifdef CHASE_SPLIT
	TbWin::g_csim_own.dq = &dq;
#endif
#ifdef CHASE_GRANT
	TbWin::g_csim_own.gq = &gq;
#endif
	TbWin::g_csim_own.req = &req;
	TbWin::g_csim_own.ret = &ret;
	TbWin::OwnInit(TbWin::g_csim_own.s, par, do_tb);
#endif
#if defined(TBWIN_DEC3)
	TbWin::TbDecider3(req, words, tb, c_ck, c_pe, c_col, c_ti, c_tj, tl, ret, do_tb);
#elif defined(TBWIN_DEC2)
	TbWin::TbDecider2(req, words, tb, c_ck, c_pe, c_col, c_ti, c_tj, tl, ret, do_tb);
#else
	TbWin::TbDecider(req, words, tb, c_ck, c_pe, c_col, c_ti, c_tj, tl, ret, do_tb);
#endif
#ifndef __SYNTHESIS__
	// the rest of the owner's run: the queued fill writes (all slots free now) and the last credits
	{
		long guard = 0;
		while (!TbWin::OwnFinished(TbWin::g_csim_own.s))
		{
			TbWin::CsimPump(words);
			if (++guard > 10000000L)
			{
				fprintf(stderr, "FAST_CHASE csim: owner did not finish\n");
				exit(6);
			}
		}
		if (!wq.empty() ||
#ifdef CHASE_SPLIT
			!dq.empty() ||
#endif
			!req.empty() || !words.empty() || !ret.empty())
		{
			fprintf(stderr, "FAST_CHASE csim: streams not empty at the end of a step\n");
			exit(7);
		}
	}
#endif
}
#define CHASE_BLOCK_ARGS                                                                                       \
	qry_store_t(&q)[N_BLOCKS], ref_store_t(&r)[N_BLOCKS], idx_t(&ql)[N_BLOCKS], idx_t(&rl)[N_BLOCKS],          \
		Penalties(&pen)[N_BLOCKS], const bool do_fill, const bool do_tb, const bool par,                       \
		chase_mem_t(&store)[N_BLOCKS], int(&c_ck)[N_BLOCKS], int(&c_pe)[N_BLOCKS], int(&c_col)[N_BLOCKS],          \
		idx_t(&c_ti)[N_BLOCKS], idx_t(&c_tj)[N_BLOCKS], int(&n_ck)[N_BLOCKS], int(&n_pe)[N_BLOCKS],            \
		int(&n_col)[N_BLOCKS], idx_t(&n_ti)[N_BLOCKS], idx_t(&n_tj)[N_BLOCKS], tb_out_t(&tb)[N_BLOCKS],         \
		idx_t(&tl)[N_BLOCKS]
template <int NB>
void ChaseBlocks(CHASE_BLOCK_ARGS)
{
#pragma HLS inline
	ChaseBlocks<NB - 1>(q, r, ql, rl, pen, do_fill, do_tb, par, store, c_ck, c_pe, c_col, c_ti, c_tj, n_ck, n_pe, n_col,
						n_ti, n_tj, tb, tl);
	AlignChaseBlock<NB - 1>(q[NB - 1], r[NB - 1], ql[NB - 1], rl[NB - 1], pen[NB - 1], do_fill, do_tb, par, store[NB - 1],
							c_ck[NB - 1], c_pe[NB - 1], c_col[NB - 1], c_ti[NB - 1], c_tj[NB - 1], n_ck[NB - 1],
							n_pe[NB - 1], n_col[NB - 1], n_ti[NB - 1], n_tj[NB - 1], tb[NB - 1], tl[NB - 1]);
}
template <>
void ChaseBlocks<0>(CHASE_BLOCK_ARGS)
{
#pragma HLS inline
}
#endif


#ifdef FAST_DBUF
// FAST_DBUF (needs FAST_KB, FAST_INST, FAST_TBOUT=2): explicit ping-pong across the batches of one call. Step s fills
// batch s into store set s%2 while, in parallel, batch s-1 is traced from the other set and written out and batch s+1
// is copied into the other input set. The step loop is unrolled by two so every buffer index is static; the two
// chains share no array, so HLS runs them concurrently (as it runs the blocks). (A dataflow region in the loop body
// was tried first: HLS did not overlap loop iterations, so fill and traceback stayed serial.)
#if !defined(FAST_KB) || !defined(FAST_INST) || FAST_TBOUT != 2
#error "FAST_DBUF needs FAST_KB, FAST_INST and FAST_TBOUT=2"
#endif
struct DbufIn
{
	qry_store_t q[N_BLOCKS];
	ref_store_t r[N_BLOCKS];
	idx_t ql[N_BLOCKS], rl[N_BLOCKS];
	Penalties pen[N_BLOCKS];
};
struct DbufMeta
{
	int ck[N_BLOCKS], pe[N_BLOCKS], col[N_BLOCKS];
	idx_t ti[N_BLOCKS], tj[N_BLOCKS];
};
static void DbufCopyIn(const bool active, int kb, const ap_uint<FAST_BEAT_BITS> *querys,
					   const ap_uint<FAST_BEAT_BITS> *references, const idx_t *query_lengths,
					   const idx_t *reference_lengths, const Penalties *penalties, DbufIn &in)
{
#pragma HLS inline off
	if (!active) return;
	const int KB_Q = kb * N_BLOCKS * FAST_QBEATS, KB_R = kb * N_BLOCKS * FAST_RBEATS, KB_N = kb * N_BLOCKS;
CopyQuerys:
	for (int j = 0; j < N_BLOCKS; j++)
	{
		qry_word_t qacc = 0;
		for (int k = 0; k < FAST_QBEATS; k++)
		{
#pragma HLS PIPELINE II = 1
			const ap_uint<FAST_BEAT_BITS> beat = querys[KB_Q + j * FAST_QBEATS + k];
			ap_uint<2 * FAST_IO_CPB> cw;
			for (int c = 0; c < FAST_IO_CPB; c++)
			{
#pragma HLS unroll
				cw.range(2 * c + 1, 2 * c) = beat.range(8 * c + 1, 8 * c);
			}
#if QRY_W == FAST_IO_CPB
			in.q[j][k] = cw;
#elif QRY_W > FAST_IO_CPB
			qacc = (cw, qacc(2 * QRY_W - 1, 2 * FAST_IO_CPB));
			if (k % (QRY_W / FAST_IO_CPB) == QRY_W / FAST_IO_CPB - 1) in.q[j][k / (QRY_W / FAST_IO_CPB)] = qacc;
#else
			for (int u = 0; u < FAST_IO_CPB / QRY_W; u++)
			{
				in.q[j][k * (FAST_IO_CPB / QRY_W) + u] = cw.range(2 * QRY_W * (u + 1) - 1, 2 * QRY_W * u);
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
			const ap_uint<FAST_BEAT_BITS> beat = references[KB_R + j * FAST_RBEATS + k];
			ref_word_t cw;
			for (int c = 0; c < FAST_IO_CPB; c++)
			{
#pragma HLS unroll
				cw.range(2 * c + 1, 2 * c) = beat.range(8 * c + 1, 8 * c);
			}
			in.r[j][k] = cw;
		}
	}
ReadMeta:
	for (int i = 0; i < N_BLOCKS; i++)
	{
		in.ql[i] = query_lengths[KB_N + i];
		in.rl[i] = reference_lengths[KB_N + i];
		in.pen[i] = penalties[KB_N + i];
	}
}

template <int B>
void FillBlock(const bool active, const qry_store_t &q, const ref_store_t &r, const idx_t ql, const idx_t rl,
			   const Penalties &pen, tb_mem_t &tbp, int &ck, int &pe, int &col, idx_t &ti, idx_t &tj)
{
#pragma HLS inline off
	if (!active) return;
	Align::Rectangular::AlignFill(q, r, ql, rl, pen, tbp, ck, pe, col, ti, tj);
}
template <int B>
void TraceBlock(const bool active, tb_mem_t &tbp, const int ck, const int pe, const int col, const idx_t ti,
				const idx_t tj, tb_out_t &tb, idx_t &tl)
{
#pragma HLS inline off
	if (!active) return;
	Traceback::TracebackFixedSize<TB_VCW>(tbp, tb, ck, pe, col, ti, tj, tl);
}
template <int NB>
void FillBlocksRec(const bool active, DbufIn &in, tb_mem_t (&tbp)[N_BLOCKS], DbufMeta &m)
{
#pragma HLS inline
	FillBlocksRec<NB - 1>(active, in, tbp, m);
	FillBlock<NB - 1>(active, in.q[NB - 1], in.r[NB - 1], in.ql[NB - 1], in.rl[NB - 1], in.pen[NB - 1], tbp[NB - 1],
					  m.ck[NB - 1], m.pe[NB - 1], m.col[NB - 1], m.ti[NB - 1], m.tj[NB - 1]);
}
template <>
void FillBlocksRec<0>(const bool, DbufIn &, tb_mem_t (&)[N_BLOCKS], DbufMeta &)
{
#pragma HLS inline
}
template <int NB>
void TraceBlocksRec(const bool active, tb_mem_t (&tbp)[N_BLOCKS], DbufMeta &m, tb_out_t (&tb)[N_BLOCKS],
					idx_t (&tl)[N_BLOCKS])
{
#pragma HLS inline
	TraceBlocksRec<NB - 1>(active, tbp, m, tb, tl);
	TraceBlock<NB - 1>(active, tbp[NB - 1], m.ck[NB - 1], m.pe[NB - 1], m.col[NB - 1], m.ti[NB - 1], m.tj[NB - 1],
					   tb[NB - 1], tl[NB - 1]);
}
template <>
void TraceBlocksRec<0>(const bool, tb_mem_t (&)[N_BLOCKS], DbufMeta &, tb_out_t (&)[N_BLOCKS], idx_t (&)[N_BLOCKS])
{
#pragma HLS inline
}
// Chain B of a step: traceback of batch kb (store set + metadata), then its output beats and end cells.
static void DbufTraceOut(const bool active, int kb, tb_mem_t (&tbp)[N_BLOCKS], DbufMeta &m,
						 tb_out_t (&tb_streams_b)[N_BLOCKS], idx_t (&tb_len_b)[N_BLOCKS],
						 ap_uint<FAST_BEAT_BITS> *tb_streams, idx_t *tb_is, idx_t *tb_js)
{
#pragma HLS inline off
	if (!active) return;
	TraceBlocksRec<N_BLOCKS>(active, tbp, m, tb_streams_b, tb_len_b);
	const int KB_N = kb * N_BLOCKS, KB_TB = kb * FAST_TB_BEATS;
	idx_t tb_rows = 0;
	for (int j = 0; j < N_BLOCKS; j++)
	{
#pragma HLS unroll
		tb_rows = tb_len_b[j] > tb_rows ? tb_len_b[j] : tb_rows;
	}
	const idx_t tb_beats = (tb_rows + FAST_TB_ROWS_PER_BEAT - 1) / FAST_TB_ROWS_PER_BEAT;
WriteTBP:
	for (idx_t k = 0; k < tb_beats; k++)
	{
#pragma HLS PIPELINE II = 1
#pragma HLS loop_tripcount min = 1 max = FAST_TB_BEATS
		ap_uint<FAST_BEAT_BITS> beat = 0;
		for (int u = 0; u < FAST_TB_ROWS_PER_BEAT; u++)
		{
#pragma HLS unroll
			for (int j = 0; j < N_BLOCKS; j++)
			{
#pragma HLS unroll
				beat.range(8 * (u * N_BLOCKS + j) + 7, 8 * (u * N_BLOCKS + j)) = (ap_uint<8>)tb_streams_b[j][k * FAST_TB_ROWS_PER_BEAT + u];
			}
		}
		tb_streams[KB_TB + k] = beat;
	}
ExtractTracebackCoordinate:
	for (int i = 0; i < N_BLOCKS; i++)
	{
		tb_is[KB_N + i] = m.ti[i];
		tb_js[KB_N + i] = m.tj[i];
	}
}
// One step: chain A fills batch s (in_f -> tbp_f, m_f); chain B traces/writes batch s-1 (tbp_t, m_t) and copies
// batch s+1 into in_n. No array is shared between the chains.
static void DbufStep(int s, int n_kb, const ap_uint<FAST_BEAT_BITS> *querys, const ap_uint<FAST_BEAT_BITS> *references,
					 const idx_t *query_lengths, const idx_t *reference_lengths, const Penalties *penalties,
					 ap_uint<FAST_BEAT_BITS> *tb_streams, idx_t *tb_is, idx_t *tb_js,
					 DbufIn &in_f, tb_mem_t (&tbp_f)[N_BLOCKS], DbufMeta &m_f,
					 tb_mem_t (&tbp_t)[N_BLOCKS], DbufMeta &m_t, DbufIn &in_n,
					 tb_out_t (&tb_streams_b)[N_BLOCKS], idx_t (&tb_len_b)[N_BLOCKS])
{
#pragma HLS inline off
	FillBlocksRec<N_BLOCKS>(s >= 0 && s < n_kb, in_f, tbp_f, m_f);
	DbufTraceOut(s >= 1 && s <= n_kb, s - 1, tbp_t, m_t, tb_streams_b, tb_len_b, tb_streams, tb_is, tb_js);
	DbufCopyIn(s + 1 < n_kb, s + 1, querys, references, query_lengths, reference_lengths, penalties, in_n);
}
#endif

#ifdef FAST_IOOV
// FAST_IOOV (notes/ioov/NOTES.md; needs FAST_KB, FAST_INST, FAST_IO, FAST_TBOUT=3): I/O overlap across the batches
// of one call. Step s copies batch s+1 into input set (s+1)%2, runs the blocks (fill + traceback, unchanged, one
// traceback store per block) on batch s from input set s%2 into output set s%2, and writes out batch s-1 from output
// set (s-1)%2. Same explicit ping-pong shape as FAST_DBUF (step loop unrolled by two, static set indices, no array
// shared between the three calls, so HLS starts them together), but only the small input/output buffers are doubled.
#if !defined(FAST_KB) || !defined(FAST_INST) || !defined(FAST_IO) || FAST_TBOUT != 3 || defined(FAST_DBUF)
#error "FAST_IOOV needs FAST_KB, FAST_INST, FAST_IO and FAST_TBOUT=3 (and not FAST_DBUF)"
#endif
struct IoovIn
{
	qry_store_t q[N_BLOCKS];
	ref_store_t r[N_BLOCKS];
	idx_t ql[N_BLOCKS], rl[N_BLOCKS];
	Penalties pen[N_BLOCKS];
};
struct IoovOut
{
	tb_out_t tb[N_BLOCKS];
	idx_t tl[N_BLOCKS], ti[N_BLOCKS], tj[N_BLOCKS];
};
static void IoovCopyIn(const bool active, int kb, const ap_uint<FAST_BEAT_BITS> *querys,
					   const ap_uint<FAST_BEAT_BITS> *references, const idx_t *query_lengths,
					   const idx_t *reference_lengths, const Penalties *penalties, IoovIn &in)
{
#pragma HLS inline off
	if (!active) return;
	const int KB_Q = kb * N_BLOCKS * FAST_QBEATS, KB_R = kb * N_BLOCKS * FAST_RBEATS, KB_N = kb * N_BLOCKS;
IoovCopyQuerys:
	for (int j = 0; j < N_BLOCKS; j++)
	{
		qry_word_t qacc = 0;
		for (int k = 0; k < FAST_QBEATS; k++)
		{
#pragma HLS PIPELINE II = 1
			const ap_uint<FAST_BEAT_BITS> beat = querys[KB_Q + j * FAST_QBEATS + k];
			ap_uint<2 * FAST_IO_CPB> cw;
			for (int c = 0; c < FAST_IO_CPB; c++)
			{
#pragma HLS unroll
				cw.range(2 * c + 1, 2 * c) = beat.range(8 * c + 1, 8 * c);
			}
#if QRY_W == FAST_IO_CPB
			in.q[j][k] = cw;
#elif QRY_W > FAST_IO_CPB
			qacc = (cw, qacc(2 * QRY_W - 1, 2 * FAST_IO_CPB));
			if (k % (QRY_W / FAST_IO_CPB) == QRY_W / FAST_IO_CPB - 1) in.q[j][k / (QRY_W / FAST_IO_CPB)] = qacc;
#else
			for (int u = 0; u < FAST_IO_CPB / QRY_W; u++)
			{
				in.q[j][k * (FAST_IO_CPB / QRY_W) + u] = cw.range(2 * QRY_W * (u + 1) - 1, 2 * QRY_W * u);
			}
#endif
		}
	}
IoovCopyReferences:
	for (int j = 0; j < N_BLOCKS; j++)
	{
		for (int k = 0; k < FAST_RBEATS; k++)
		{
#pragma HLS PIPELINE II = 1
			const ap_uint<FAST_BEAT_BITS> beat = references[KB_R + j * FAST_RBEATS + k];
			ref_word_t cw;
			for (int c = 0; c < FAST_IO_CPB; c++)
			{
#pragma HLS unroll
				cw.range(2 * c + 1, 2 * c) = beat.range(8 * c + 1, 8 * c);
			}
			in.r[j][k] = cw;
		}
	}
IoovReadMeta:
	for (int i = 0; i < N_BLOCKS; i++)
	{
		in.ql[i] = query_lengths[KB_N + i];
		in.rl[i] = reference_lengths[KB_N + i];
		in.pen[i] = penalties[KB_N + i];
	}
}
template <int B>
void IoovBlock(const bool active, const qry_store_t &q, const ref_store_t &r, const idx_t ql, const idx_t rl,
			   const Penalties &pen, idx_t &ti, idx_t &tj, tb_out_t &tb, idx_t &tl)
{
#pragma HLS inline off
	if (!active) return;
	Align::BANDING_NAMESPACE::AlignStatic(q, r, ql, rl, pen, ti, tj, tb, tl);
}
template <int NB>
void IoovBlocksRec(const bool active, IoovIn &in, IoovOut &o)
{
#pragma HLS inline
	IoovBlocksRec<NB - 1>(active, in, o);
	IoovBlock<NB - 1>(active, in.q[NB - 1], in.r[NB - 1], in.ql[NB - 1], in.rl[NB - 1], in.pen[NB - 1],
					  o.ti[NB - 1], o.tj[NB - 1], o.tb[NB - 1], o.tl[NB - 1]);
}
template <>
void IoovBlocksRec<0>(const bool, IoovIn &, IoovOut &)
{
#pragma HLS inline
}
static void IoovWriteOut(const bool active, int kb, IoovOut &o, ap_uint<FAST_BEAT_BITS> *tb_streams, idx_t *tb_is,
						 idx_t *tb_js)
{
#pragma HLS inline off
	if (!active) return;
	const int KB_N = kb * N_BLOCKS, KB_TB = kb * FAST_TB_BEATS;
	idx_t tb_rows = 0;
	for (int j = 0; j < N_BLOCKS; j++)
	{
#pragma HLS unroll
		tb_rows = o.tl[j] > tb_rows ? o.tl[j] : tb_rows;
	}
	const idx_t tb_beats = (tb_rows + FAST_TB_ROWS_PER_BEAT - 1) / FAST_TB_ROWS_PER_BEAT;
IoovWriteTBP:
	for (idx_t k = 0; k < tb_beats; k++)
	{
#pragma HLS PIPELINE II = 1
#pragma HLS loop_tripcount min = 1 max = FAST_TB_BEATS
		ap_uint<FAST_BEAT_BITS> beat = 0;
		for (int u = 0; u < FAST_TB_ROWS_PER_BEAT; u++)
		{
#pragma HLS unroll
			for (int j = 0; j < N_BLOCKS; j++)
			{
#pragma HLS unroll
				beat.range(8 * (u * N_BLOCKS + j) + 7, 8 * (u * N_BLOCKS + j)) = (ap_uint<8>)o.tb[j][k].range(3 * u + 2, 3 * u);
			}
		}
		tb_streams[KB_TB + k] = beat;
	}
IoovWriteCoords:
	for (int i = 0; i < N_BLOCKS; i++)
	{
		tb_is[KB_N + i] = o.ti[i];
		tb_js[KB_N + i] = o.tj[i];
	}
}
// One step: blocks on batch s (in_c -> out_c), write-out of batch s-1 (out_w), copy-in of batch s+1 (in_n).
static void IoovStep(int s, int n_kb, const ap_uint<FAST_BEAT_BITS> *querys, const ap_uint<FAST_BEAT_BITS> *references,
					 const idx_t *query_lengths, const idx_t *reference_lengths, const Penalties *penalties,
					 ap_uint<FAST_BEAT_BITS> *tb_streams, idx_t *tb_is, idx_t *tb_js,
					 IoovIn &in_c, IoovOut &out_c, IoovOut &out_w, IoovIn &in_n)
{
#pragma HLS inline off
	IoovBlocksRec<N_BLOCKS>(s >= 0 && s < n_kb, in_c, out_c);
	IoovWriteOut(s >= 1 && s <= n_kb, s - 1, out_w, tb_streams, tb_is, tb_js);
	IoovCopyIn(s + 1 < n_kb, s + 1, querys, references, query_lengths, reference_lengths, penalties, in_n);
}
#endif

/*
 IMPORTANT: the indexing of the shift register is shift from smaller index to larger index.
 */
extern "C"
{

	void seq_align_multiple_static(
#ifdef FAST_IO
		const ap_uint<FAST_BEAT_BITS> (&querys)[FAST_KBM * N_BLOCKS * FAST_QBEATS],
		const ap_uint<FAST_BEAT_BITS> (&references)[FAST_KBM * N_BLOCKS * FAST_RBEATS],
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
		idx_t (&tb_is)[FAST_KBM * N_BLOCKS], idx_t (&tb_js)[FAST_KBM * N_BLOCKS]
#ifndef NO_TRACEBACK
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
		, ap_uint<FAST_BEAT_BITS> (&tb_streams)[FAST_KBM * FAST_TB_BEATS]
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
	){
#ifdef U50_BUNDLES
		// depth = element counts; used only by C/RTL co-simulation (without it cosim truncated tb_streams).
#ifdef FAST_IO
		const int PRAGMA_QRY_DEPTH = FAST_KBM * FAST_QBEATS * N_BLOCKS;
		const int PRAGMA_REF_DEPTH = FAST_KBM * FAST_RBEATS * N_BLOCKS;
#else
		const int PRAGMA_QRY_DEPTH = MAX_QUERY_LENGTH * N_BLOCKS;
		const int PRAGMA_REF_DEPTH = MAX_REFERENCE_LENGTH * N_BLOCKS;
#endif
		const int PRAGMA_NKB_DEPTH = FAST_KBM * N_BLOCKS;
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
		const int PRAGMA_TB_DEPTH = FAST_KBM * FAST_TB_BEATS;
#else
		const int PRAGMA_TB_DEPTH = (MAX_QUERY_LENGTH + MAX_REFERENCE_LENGTH) * N_BLOCKS;
#endif
		// U50 port: explicit m_axi bundles so inputs, small metadata and traceback output can be
		// mapped to separate HBM pseudo-channels (F1 build used the single default bundle on DDR).
#pragma HLS INTERFACE m_axi port = querys bundle = gmem0 offset = slave depth = PRAGMA_QRY_DEPTH
#pragma HLS INTERFACE m_axi port = references bundle = gmem0 offset = slave depth = PRAGMA_REF_DEPTH
#pragma HLS INTERFACE m_axi port = query_lengths bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = reference_lengths bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = penalties bundle = gmem1 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = tb_is bundle = gmem2 offset = slave depth = PRAGMA_NKB_DEPTH
#pragma HLS INTERFACE m_axi port = tb_js bundle = gmem2 offset = slave depth = PRAGMA_NKB_DEPTH
#ifndef NO_TRACEBACK
#ifdef TB_OUT_NO_WIDEN
#pragma HLS INTERFACE m_axi port = tb_streams bundle = gmem2 offset = slave depth = PRAGMA_TB_DEPTH max_widen_bitwidth = 8
#else
#pragma HLS INTERFACE m_axi port = tb_streams bundle = gmem2 offset = slave depth = PRAGMA_TB_DEPTH
#endif
#endif
#endif
#ifdef FAST_IOOV
		IoovIn in0, in1;
		IoovOut out0, out1;
#pragma HLS array_partition variable = in0.q type = complete dim = 1
#pragma HLS array_partition variable = in0.r type = complete dim = 1
#pragma HLS array_partition variable = in1.q type = complete dim = 1
#pragma HLS array_partition variable = in1.r type = complete dim = 1
#pragma HLS array_partition variable = in0.ql type = complete
#pragma HLS array_partition variable = in0.rl type = complete
#pragma HLS array_partition variable = in0.pen type = complete
#pragma HLS array_partition variable = in1.ql type = complete
#pragma HLS array_partition variable = in1.rl type = complete
#pragma HLS array_partition variable = in1.pen type = complete
#pragma HLS array_partition variable = out0.tb type = complete dim = 1
#pragma HLS array_partition variable = out1.tb type = complete dim = 1
#pragma HLS array_partition variable = out0.tl type = complete
#pragma HLS array_partition variable = out0.ti type = complete
#pragma HLS array_partition variable = out0.tj type = complete
#pragma HLS array_partition variable = out1.tl type = complete
#pragma HLS array_partition variable = out1.ti type = complete
#pragma HLS array_partition variable = out1.tj type = complete
#pragma HLS allocation function instances = IoovStep limit = 1
		// Step -1 only copies batch 0 into in0 (one IoovCopyIn instance; see FAST_DBUF's routing note).
	IoovSteps:
		for (int s = -1; s <= n_kb; s += 2)
		{
#pragma HLS loop_tripcount min = 1 max = FAST_KB_MAX / 2 + 1
			IoovStep(s, n_kb, querys, references, query_lengths, reference_lengths, penalties, tb_streams, tb_is, tb_js,
					 in1, out1, out0, in0);
			IoovStep(s + 1, n_kb, querys, references, query_lengths, reference_lengths, penalties, tb_streams, tb_is, tb_js,
					 in0, out0, out1, in1);
		}
#elif defined(FAST_DBUF)
		DbufIn in0, in1;
		DbufMeta m0, m1;
		tb_mem_t tbp0[N_BLOCKS], tbp1[N_BLOCKS];
		tb_out_t tb_streams_b[N_BLOCKS];
		idx_t tb_len_b[N_BLOCKS];
#pragma HLS array_partition variable = in0.q type = complete dim = 1
#pragma HLS array_partition variable = in0.r type = complete dim = 1
#pragma HLS array_partition variable = in1.q type = complete dim = 1
#pragma HLS array_partition variable = in1.r type = complete dim = 1
#pragma HLS array_partition variable = in0.ql type = complete
#pragma HLS array_partition variable = in0.rl type = complete
#pragma HLS array_partition variable = in0.pen type = complete
#pragma HLS array_partition variable = in1.ql type = complete
#pragma HLS array_partition variable = in1.rl type = complete
#pragma HLS array_partition variable = in1.pen type = complete
#pragma HLS array_partition variable = m0.ck type = complete
#pragma HLS array_partition variable = m0.pe type = complete
#pragma HLS array_partition variable = m0.col type = complete
#pragma HLS array_partition variable = m0.ti type = complete
#pragma HLS array_partition variable = m0.tj type = complete
#pragma HLS array_partition variable = m1.ck type = complete
#pragma HLS array_partition variable = m1.pe type = complete
#pragma HLS array_partition variable = m1.col type = complete
#pragma HLS array_partition variable = m1.ti type = complete
#pragma HLS array_partition variable = m1.tj type = complete
#pragma HLS array_partition variable = tbp0 type = complete dim = 1
#pragma HLS array_partition variable = tbp1 type = complete dim = 1
#pragma HLS array_partition variable = tb_len_b type = complete
#pragma HLS array_partition variable = tb_streams_b type = complete dim = 1
		const int PRAGMA_TB_RPB = FAST_TB_ROWS_PER_BEAT;
#pragma HLS array_partition variable = tb_streams_b type = cyclic factor = PRAGMA_TB_RPB dim = 2
#if TB_IMPL == 1
#pragma HLS bind_storage variable = tbp0 type = ram_1p impl = bram
#pragma HLS bind_storage variable = tbp1 type = ram_1p impl = bram
#elif TB_IMPL == 2
#pragma HLS bind_storage variable = tbp0 type = ram_1p impl = uram
#pragma HLS bind_storage variable = tbp1 type = ram_1p impl = uram
#endif
#pragma HLS allocation function instances = DbufStep limit = 1
		// Starts at step -1, which only copies batch 0 into in0 (no separate prologue copy: one DbufCopyIn instance;
		// the first build had two and failed routing, 302,651 overlaps at 32 blocks).
	KSteps:
		for (int s = -1; s <= n_kb; s += 2)
		{
#pragma HLS loop_tripcount min = 1 max = FAST_KB_MAX / 2 + 1
			DbufStep(s, n_kb, querys, references, query_lengths, reference_lengths, penalties, tb_streams, tb_is, tb_js,
					 in1, tbp1, m1, tbp0, m0, in0, tb_streams_b, tb_len_b);
			DbufStep(s + 1, n_kb, querys, references, query_lengths, reference_lengths, penalties, tb_streams, tb_is, tb_js,
					 in0, tbp0, m0, tbp1, m1, in1, tb_streams_b, tb_len_b);
		}
#else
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
#ifdef FAST_CHASE
		// the blocks' stores live for the whole call (batch kb's fill in step kb, its traceback in step kb + 1)
		chase_mem_t chase_store[N_BLOCKS];
#pragma HLS array_partition variable = chase_store type = complete dim = 1
#ifdef CHASE_COLWE
#pragma HLS array_partition variable = chase_store type = complete dim = 2
#endif
#pragma HLS bind_storage variable = chase_store type = ram_s2p impl = uram latency = 3
		// traceback start of the batch filled in the previous step (c_*) and in this step (n_*)
		int c_ck[N_BLOCKS], c_pe[N_BLOCKS], c_col[N_BLOCKS], n_ck[N_BLOCKS], n_pe[N_BLOCKS], n_col[N_BLOCKS];
		idx_t c_ti[N_BLOCKS], c_tj[N_BLOCKS], n_ti[N_BLOCKS], n_tj[N_BLOCKS];
#pragma HLS array_partition variable = c_ck type = complete
#pragma HLS array_partition variable = c_pe type = complete
#pragma HLS array_partition variable = c_col type = complete
#pragma HLS array_partition variable = c_ti type = complete
#pragma HLS array_partition variable = c_tj type = complete
#pragma HLS array_partition variable = n_ck type = complete
#pragma HLS array_partition variable = n_pe type = complete
#pragma HLS array_partition variable = n_col type = complete
#pragma HLS array_partition variable = n_ti type = complete
#pragma HLS array_partition variable = n_tj type = complete
		for (int j = 0; j < N_BLOCKS; j++)
		{
#pragma HLS unroll
			n_ck[j] = 0;
			n_pe[j] = 0;
			n_col[j] = 0;
			n_ti[j] = 0;
			n_tj[j] = 0;
		}
#endif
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

#ifdef FAST_KB
	// One invocation runs n_kb batches; batch kb's data sits right after batch kb-1's in every buffer.
#ifdef FAST_CHASE
	// FAST_CHASE: n_kb + 1 steps; step kb copies in batch kb, fills it and traces batch kb - 1, then writes kb - 1 out
	KBatch:
		for (int kb = 0; kb <= n_kb; kb++)
		{
#pragma HLS loop_tripcount min = 2 max = FAST_KB_MAX + 1
		const bool do_fill = kb < n_kb, do_tb = kb > 0;
		const int KB_Q = kb * N_BLOCKS * FAST_QBEATS, KB_R = kb * N_BLOCKS * FAST_RBEATS, KB_N = kb * N_BLOCKS,
				  KB_NO = (kb - 1) * N_BLOCKS, KB_TB = (kb - 1) * FAST_TB_BEATS;
		if (do_fill)
		{
#else
	KBatch:
		for (int kb = 0; kb < n_kb; kb++)
		{
#pragma HLS loop_tripcount min = 1 max = FAST_KB_MAX
		const int KB_Q = kb * N_BLOCKS * FAST_QBEATS, KB_R = kb * N_BLOCKS * FAST_RBEATS, KB_N = kb * N_BLOCKS,
				  KB_TB = kb * FAST_TB_BEATS;
#endif
#else
		const int KB_Q = 0, KB_R = 0, KB_N = 0;
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
		const int KB_TB = 0;
#endif
#endif
#if defined(FAST_IO)
		// Block-major input, 64 chars (bytes) per 512-bit beat: N_B * L / 64 beats per array.
	CopyQuerys:
		for (int j = 0; j < N_BLOCKS; j++)
		{
			qry_word_t qacc = 0;
			for (int k = 0; k < FAST_QBEATS; k++)
			{
#pragma HLS PIPELINE II = 1
				const ap_uint<FAST_BEAT_BITS> beat = querys[KB_Q + j * FAST_QBEATS + k];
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
				const ap_uint<FAST_BEAT_BITS> beat = references[KB_R + j * FAST_RBEATS + k];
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
			query_lengths_b[i] = query_lengths[KB_N + i];
		}

	ReadReferenceLengths:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			reference_lengths_b[i] = reference_lengths[KB_N + i];
		}

	ReadPenalties:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			penalties_b[i] = penalties[KB_N + i];
		}
#ifdef FAST_CHASE
		}  // do_fill
#endif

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

#ifdef FAST_CHASE
		for (int j = 0; j < N_BLOCKS; j++)
		{
#pragma HLS unroll
			c_ck[j] = n_ck[j];
			c_pe[j] = n_pe[j];
			c_col[j] = n_col[j];
			c_ti[j] = n_ti[j];
			c_tj[j] = n_tj[j];
		}
		ChaseBlocks<N_BLOCKS>(querys_b, references_b, query_lengths_b, reference_lengths_b, penalties_b, do_fill, do_tb,
							  (kb & 1) != 0, chase_store, c_ck, c_pe, c_col, c_ti, c_tj, n_ck, n_pe, n_col, n_ti, n_tj,
							  tb_streams_b, tb_len_b);
		if (do_tb)
		{
#elif defined(FAST_INST)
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
			tb_streams[KB_TB + k] = beat;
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
#ifdef FAST_CHASE
			tb_is[KB_NO + i] = c_ti[i];
			tb_js[KB_NO + i] = c_tj[i];
#else
			tb_is[KB_N + i] = tb_is_b[i];
			tb_js[KB_N + i] = tb_js_b[i];
#endif
		}
#ifdef FAST_CHASE
		}  // do_tb
#endif
#ifdef FAST_KB
		}  // KBatch
#endif

#ifdef SCORED
	ExtractAlignmentScores:
		for (int i = 0; i < N_BLOCKS; i++)
		{
			scores[i] = scores_b[i];
		}	
#endif
#endif  // FAST_IOOV / FAST_DBUF

	}
}
