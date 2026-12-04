// mutation tests only: variant-only alias (csim_affine_fast2.sh passes -DFAST_* to the variant alone)
#if defined(FAST_MUT_RELOC) && !defined(TB_RELOC_MUT)
#define TB_RELOC_MUT FAST_MUT_RELOC
#endif
#ifndef VPP_CLI
#include "../../include/align.h"
#include "../../kernels/dtw/params.h" // FIXME: Temporarily being the DTW Kernel
#else
#include "align.h"
#include "params.h"
#include <type_traits>
#endif

using namespace hls;

#ifdef FAST_ATBWIN
// [dphls_swg_fast] streaming affine traceback (notes/swg_fast/NOTES.md)
#include "tb_awin.h"
#ifndef __SYNTHESIS__
TbAWin::CsimReader TbAWin::g_csim_ard;
#ifdef FAST_ACHASE
TbAWin::AchCsim TbAWin::g_csim_own;
#endif
#endif
#endif

#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))


#ifdef CMAKEDEBUG
#include "host_utils.h"
#endif


void Align::ShiftReference(
	char_t (&local_reference)[PE_NUM], const ref_store_t &reference,
	int idx, int ref_len)
{
#ifdef FAST_IO
    Utils::Array::ShiftRight<char_t, PE_NUM>(local_reference, idx < ref_len ? (char_t)FastCharAt<REF_W, REF_WORDS>(reference, idx) : ZERO_CHAR);
#else
    Utils::Array::ShiftRight<char_t, PE_NUM>(local_reference, idx < ref_len ? reference[idx] : ZERO_CHAR);
#endif
}

void Align::PrepareScoresArr(
	dp_mem_block_t &dp_mem_in,
	score_vec_t (&init_col_scr)[PE_NUM], int id,
	score_vec_t (&last_chunk_scr)[2],
	wavefront_scores_t &up_out,
	wavefront_scores_t &diag_out,
	wavefront_scores_t &left_out)
{

	// prepare scores for PE 0
	up_out[0] = last_chunk_scr[0];
	diag_out[0] = last_chunk_scr[1];
	left_out[0] = dp_mem_in[0][0];

	for (int i = 1; i < PE_NUM; i++)
	{
#pragma HLS unroll
		up_out[i] = dp_mem_in[0][i - 1];
		diag_out[i] = dp_mem_in[1][i - 1];
		left_out[i] = dp_mem_in[0][i];
	}

	if (id < PE_NUM)
	{
		left_out[id] = init_col_scr[id];
	}
}

void Align::InitializeChunkCoordinates(idx_t chunk_row_offset, idx_t chunk_col_offset, hls::vector<idx_t, PE_NUM> &ic, hls::vector<idx_t, PE_NUM> &jc)
{
	for (int i = 0; i < PE_NUM; i++)
	{
#pragma HLS unroll
		ic[i] = chunk_row_offset + i;
		jc[i] = chunk_col_offset - i;
	}
}


void Align::Rectangular::MapPredicate(
	const idx_t wavefront,
	const idx_t ref_len, const idx_t qry_len,  // This query length is local query length in chunk, always less than PE_NUM
	bool (&row_pred)[PE_NUM],
	const bool (&col_pred)[PE_NUM],
	bool (&pred)[PE_NUM])
{
    Utils::Array::ShiftRight(row_pred, wavefront < ref_len);
	for (idx_t i = 0; i < PE_NUM; i++){
#pragma HLS unroll
		pred[i] = row_pred[i] && col_pred[i];
	
	}
}

#ifdef BANDED
void Align::MapPredicateBanded(
	int start_index,
	int stop_index,
	idx_t chunk_row_offset,
	idx_t (&ics)[PE_NUM],
	idx_t (&jcs)[PE_NUM],
	idx_t (&col_lim_left)[PE_NUM],
	idx_t (&col_lim_right)[PE_NUM],
	const int query_len,
	const idx_t ref_len,
	bool (&predicate)[PE_NUM])
{

	for (int i = 0; i < PE_NUM; i++)
	{
#pragma HLS unroll
		int minPos = MAX(0, jcs[i] - FIXED_BANDWIDTH + 1);
		int maxPos = MIN(ref_len, jcs[i] + FIXED_BANDWITH);
		predicate[i] = (minPos <= ics[i] && ics[i] < maxPos && 0 <= jcs[i] && jcs[i] < query_len);
	}
}
#endif

void Align::Rectangular::ChunkCompute(
	idx_t chunk_row_offset,
	input_char_block_t &local_query,
	const ref_store_t &reference,
	chunk_col_scores_inf_t &init_col_scr,
	score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH],
#ifdef FAST_CHUNK
#ifndef FAST_INIT
	const score_vec_t (&init_col_glob)[MAX_QUERY_LENGTH],
#else
	FastInitAcc &col_acc,
#endif
	score_vec_t &col_carry,
#endif
	idx_t &p_col_offset, idx_t ck_idx,
	idx_t global_query_length, idx_t query_length, idx_t reference_length,
	const bool (&col_pred)[PE_NUM],
	const Penalties &penalties,
#ifdef LOCAL_TRANSITION_MATRIX
	const type_t (&transitions)[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
	ScorePack (&max)[PE_NUM]
#ifndef NO_TRACEBACK
#if defined(TB_LP) && TB_LP
	, tb_word_t (&lp_stage)[LP_SDEPTH], int lp_fw, LPAff::EncState &lp_enc, int lp_pbase, int lp_cbase,
	lp_pres_t (&lp_pres)[LP_NENC * LP_NWMAX], lp_ckpt_t (&lp_ckpt)[LP_NENC * LP_NCKPT],
	lp_line_t (&lp_z)[LP_ZLINES]
#else
	, tb_mem_t &chunk_tbp_out
#endif
#endif
#ifdef CMAKEDEBUG
	, Container &debugger
#endif
)
{
#if (defined(FAST_INIT) || defined(FAST_IO)) && !defined(FAST_CHUNK)
	// Keep ChunkCompute inlined into Iterating_Chunks as in the unmodified kernel (HLS stopped auto-inlining it
	// with FAST_INIT or FAST_IO, which serialised the 128-cycle predicate clear after PrepareLocals: +132 cycles
	// per chunk).
#pragma HLS inline
#endif
    bool predicate[PE_NUM];
	bool row_pred[PE_NUM];
#ifdef FAST_CHUNK
#pragma HLS array_partition variable = predicate type = complete
#pragma HLS array_partition variable = row_pred type = complete
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		predicate[k] = false;
		row_pred[k] = false;
	}
#else
    Utils::Init::ArrSet<bool, PE_NUM>(predicate, false);
	Utils::Init::ArrSet<bool, PE_NUM>(row_pred, false);
#endif

#ifdef CMAKEDEBUG
//	// print predicate
//	cout << "Predicate: ";
//	for (int j = 0; j < PE_NUM; j++)
//	{
//		cout << predicate[j];
//	}
//	cout << endl;
#endif

	char_t local_reference[PE_NUM]; // local reference
	tbp_vec_t tbp_out;
	dp_mem_block_t dp_mem;
	score_vec_t score_buff[PE_NUM + 1];

#ifdef CMAKEDEBUG
	// clear local reference buffer
	for (int i = 0; i < PE_NUM; i++)
	{
		local_reference[i] = ZERO_CHAR;
	}
#endif

#pragma HLS array_partition variable = local_query type = complete
#pragma HLS array_partition variable = local_reference type = complete
#pragma HLS array_partition variable = dp_mem type = complete
#pragma HLS array_partition variable = tbp_out type = complete

#ifdef FAST_CHUNK
	dp_mem[0][0] = col_carry; // upper-left corner: column score of row chunk_row_offset-1 (0 for chunk 0)
	// Column init score of row chunk_row_offset+i, injected in wavefront i < PE_NUM. It is held in a register one
	// wavefront ahead (col_next), so no adder / array read sits in front of the PE recurrence.
	score_vec_t col_next;
#ifdef FAST_INIT
	FastInitStep(col_acc, penalties);
	col_next = FastInitCol(col_acc);
#else
	col_next = init_col_glob[chunk_row_offset];
#endif
#endif
#if !defined(FAST_CHUNK)
	dp_mem[0][0] = init_col_scr[0];
#endif
#ifdef FAST_INIT
	FastInitAcc row_acc; // chunk 0: initial row scores, same additions as the stock InitRow (kernel hooks)
	FastInitReset(row_acc, penalties);
#endif
#if defined(TP_PSB_ONEHOT) && TP_PSB_ONEHOT
	// [dphls_tp] psb_hot[j] == (i == j): a registered one-hot shift register replaces the per-element compare of the
	// 32-bit wavefront counter with j (which sat at the head of the PE recurrence path). Same assignments as
	// PrepareScoreBuffer, so results are unchanged.
	bool psb_hot[PE_NUM];
#pragma HLS array_partition variable = psb_hot type = complete
	for (int j = 0; j < PE_NUM; j++)
	{
#pragma HLS unroll
		psb_hot[j] = (j == 0);
	}
#endif

#if defined(TB_LP) && TB_LP
	// LP: chunk ck_idx-1 is encoded (read back descending from staging) while chunk ck_idx is filled. A short last
	// chunk (query_length < PE_NUM) still needs reference_length + PE_NUM - 1 encoder steps: the loop runs that long
	// and the fill's only side-effecting write for i >= reference_length + query_length - 1 (the staging write) is
	// predicated off (PreserveRowScore is already predicated off there: col_pred[PE_NUM-1] is false).
	const idx_t lp_fill_n = reference_length + query_length - 1;
	const idx_t lp_nw = reference_length + PE_NUM - 1;
	const bool lp_enc_on = ck_idx > 0;
	const idx_t lp_trip = lp_enc_on ? lp_nw : lp_fill_n;
	const int lp_fr = 1 - lp_fw; // chunk ck_idx-1 has the opposite flip
Iterating_Wavefronts:
	for (idx_t i = 0; i < lp_trip; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false
#pragma HLS dependence variable = lp_stage type = inter false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#else
#pragma HLS loop_tripcount min = 1 max = LP_NWMAX
#endif
#else
Iterating_Wavefronts:
	for (idx_t i = 0; i < reference_length + query_length - 1; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#endif
#endif

		// std::cout << i << std::endl;

		Align::Rectangular::MapPredicate(i, reference_length, query_length, row_pred, col_pred, predicate);

		Align::ShiftReference(local_reference, reference, i, reference_length);
#if defined(FAST_INIT) || defined(FAST_CHUNK)
		// PrepareScoreBuffer with on-the-fly initial scores (same values, same guards).
#ifdef FAST_INIT
		FastInitStep(row_acc, penalties);
#endif
		if (i < MAX_REFERENCE_LENGTH)
		{
#ifdef FAST_INIT
			if (ck_idx == 0) score_buff[0] = FastInitRow(row_acc);
			else score_buff[0] = init_row_scr[i];
#else
			score_buff[0] = init_row_scr[i];
#endif
		}
#ifdef FAST_CHUNK
#if defined(TP_PSB_ONEHOT) && TP_PSB_ONEHOT
		for (int j = 0; j < PE_NUM; j++)
		{
#pragma HLS unroll
			if (psb_hot[j])
			{
				score_buff[j + 1] = col_next;
			}
		}
#else
		if (i < PE_NUM)
		{
			score_buff[i + 1] = col_next;
		}
#endif
		if (i < PE_NUM)
		{
#ifndef FAST_MUT_NOCARRY // (mutation test only: without it the next chunk's corner is stale; must break the gate)
			col_carry = col_next;
#endif
			if (i + 1 < PE_NUM)
			{
#ifdef FAST_INIT
				FastInitStep(col_acc, penalties);
				col_next = FastInitCol(col_acc);
#else
				col_next = init_col_glob[chunk_row_offset + i + 1];
#endif
			}
		}
#else // FAST_INIT without FAST_CHUNK: column scores in the local init_col_scr (PrepareLocalsFast)
#if defined(TP_PSB_ONEHOT) && TP_PSB_ONEHOT
		for (int j = 0; j < PE_NUM; j++)
		{
#pragma HLS unroll
			if (psb_hot[j])
			{
				score_buff[j + 1] = init_col_scr[j + 1];
			}
		}
#else
		if (i < PE_NUM)
		{
			score_buff[i + 1] = init_col_scr[i + 1];
		}
#endif
#endif
#else
#if defined(TP_PSB_ONEHOT) && TP_PSB_ONEHOT
		if (i < MAX_REFERENCE_LENGTH)
		{
			score_buff[0] = init_row_scr[i];
		}
		for (int j = 0; j < PE_NUM; j++)
		{
#pragma HLS unroll
			if (psb_hot[j])
			{
				score_buff[j + 1] = init_col_scr[j + 1];
			}
		}
#else
		Align::PrepareScoreBuffer(score_buff, i, init_col_scr, init_row_scr);
#endif
#endif
#if defined(TP_PSB_ONEHOT) && TP_PSB_ONEHOT
		for (int j = PE_NUM - 1; j > 0; j--)
		{
#pragma HLS unroll
			psb_hot[j] = psb_hot[j - 1];
		}
		psb_hot[0] = false;
#endif
		Align::UpdateDPMemSep(dp_mem, score_buff);

		PE::PEUnrollSep(
			dp_mem,
			local_query,
			local_reference,
			penalties,
#ifdef LOCAL_TRANSITION_MATRIX
			transitions, 
#endif
			score_buff,
			tbp_out);

#ifndef NO_TRACEBACK
#if defined(TB_LP) && TB_LP
		if (lp_enc_on)
		{
			const int lp_w = lp_nw - 1 - i;
			const tb_word_t lp_word = lp_stage[LP_SADDR(lp_fr, lp_w)];
			LPAff::EncStep(lp_word, i, lp_w, lp_pbase, lp_cbase, lp_enc, lp_pres, lp_ckpt, lp_z);
		}
		if (i < lp_fill_n)
			lp_stage[LP_SADDR(lp_fw, i)] = TBMem::Pack(tbp_out);
#else
		Align::ArrangeTBP(tbp_out, p_col_offset, predicate, chunk_tbp_out);
#endif
#endif

#ifdef CMAKEDEBUG
		for (int j = 0; j < PE_NUM; j++)
		{
			debugger.set_score(chunk_row_offset, 0, j, i, score_buff[j + 1], predicate[j]);
		}
#endif

		// This should happen before Arrange TBP Arr
		// Because it doesn't increment PE offsets
		// while ArrangeTBPArr does
		Align::PreserveRowScore(
			init_row_scr,
			score_buff[PE_NUM], // score_buff is of the length PE_NUM+1
			predicate[PE_NUM - 1],
			idx_t(i-PE_NUM+1));

		ALIGN_TYPE::UpdatePEMaximum(score_buff, max,  chunk_row_offset, i, p_col_offset, ck_idx, predicate,
                                    global_query_length, reference_length);

		p_col_offset++;
	}
}

#ifdef FAST_ADIFF
#if !defined(FAST_INIT) || !defined(FAST_CHUNK) || defined(NO_TRACEBACK) || defined(CMAKEDEBUG) || defined(LOCAL_TRANSITION_MATRIX) || (defined(SCORED) && !defined(ADIFF_LOCAL)) || (defined(TB_LP) && TB_LP) || TB_SCHEME == 0 || defined(BANDED)
#error "FAST_ADIFF supports the FAST_INIT + FAST_CHUNK global/local-affine bin/r3 configuration only"
#endif
// FAST_ADIFF: ChunkCompute's wavefront loop with the affine difference PE (affdiff.h). Per PE: own registers
// v, x (FAST_ADIFF_W bits) and the I-extend flag; to the PE below: u, y and the D-extend flag. No score_vec_t, no
// diagonal register, no corner / column carries, no FastInit accumulators.
//   row above the strip: chunk 0 -> U = oe (column 0) / ext, y = oe, flag 0 (D(-1,j) = NINF: open wins);
//                        chunk > 0 -> init_row_diff[i], written below by PE_NUM-1 where PreserveRowScore wrote.
//   left column:         v = oe (row 0 of the query) / ext, x = oe, flag 0 (I(i,-1) = NINF); each PE's registers
//                        hold these until its first valid cell (row_pred[k]), replacing the score_buff[i+1] injection.
// Invalid cells compute don't-care values that reach no valid cell (as FAST_DIFF in dphls_diff): a PE's own
// registers load only on valid cells, the u/y/flag word reaches the PE below on the same column one wavefront later
// (valid iff this one is), rows past the query are never read. Their pointers are always valid digits (H source
// 1..3) and are never read by the traceback.
#ifdef ADIFF_TSTAT
// [dphls_swg_lean4] ADIFF_TSTAT: per-block tracker module. The trackers are statics of this non-inlined function
// (one instance per block: B), so they are registers of its own RTL module: no copy into / out of the wavefront loop,
// no loop-entry init mux, no AlignStatic copies. Called once per wavefront-loop iteration:
//   rst (first iteration of strip 0): every trk_h = ADIFF_TRK_INIT (trk_pc / trk_ck are only read at a PE whose
//       trk_h was written in this alignment, or replaced by 0 when no cell was valid: no reset);
//   update: as FAST_TRK_BELOW (pv = predicate of the previous wavefront, hv = H of that cell, strict '>');
//   read: the tracker of PE ridx BEFORE this call's update (the reduction iterations make no update).
template <int B>
void ADiffTrkStep(const bool rst, const bool (&pv)[PE_NUM], const adiff_h_t (&hv)[PE_NUM], const adiff_trkc_t i_trk,
				  const adiff_trkk_t ck, const ap_uint<AdiffClog2(PE_NUM)> ridx, adiff_h_t &rh, adiff_trkc_t &rpc,
				  adiff_trkk_t &rck)
{
#pragma HLS inline off
#pragma HLS pipeline II = 1
#pragma HLS array_partition variable = pv type = complete
#pragma HLS array_partition variable = hv type = complete
	static adiff_h_t th[PE_NUM];
	static adiff_trkc_t tp[PE_NUM];
	static adiff_trkk_t tc[PE_NUM];
#pragma HLS array_partition variable = th type = complete
#pragma HLS array_partition variable = tp type = complete
#pragma HLS array_partition variable = tc type = complete
#ifndef __SYNTHESIS__
	// csim: at every alignment start trk_pc / trk_ck are overwritten with garbage (hardware: whatever the last
	// alignment left), which proves they need no reset
	if (rst)
	{
		static unsigned lcg = 991u + B;
		for (int k = 0; k < PE_NUM; k++)
		{
			lcg = lcg * 1103515245u + 12345u; tp[k] = (adiff_trkc_t)(lcg >> 7);
			lcg = lcg * 1103515245u + 12345u; tc[k] = (adiff_trkk_t)(lcg >> 9);
		}
	}
#endif
	rh = th[ridx];
	rpc = tp[ridx];
	rck = tc[ridx];
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		if (rst)
			th[k] = ADIFF_TRK_INIT;
#ifdef FAST_MUT_TRK
		else if (pv[k] && hv[k] >= th[k])  // mutation test only: the last of tied maxima wins
#else
		else if (pv[k] && hv[k] > th[k])
#endif
		{
			th[k] = hv[k];
			tp[k] = i_trk;
			tc[k] = ck;
		}
	}
}
#endif

// [dphls_swg_lean4] ADIFF_DCINIT: the wavefront loop's pipeline registers whose initial value no valid cell reads
// (u/y/fd_buff, dbuf/zbuf, lr[1..], sp_reg[1..]: each is rewritten by the PE above / the loop head before the first
// valid cell that reads it) get no loop-entry init: no init mux / reset fan-out. csim writes random values instead.
#ifdef ADIFF_DCINIT
#ifndef __SYNTHESIS__
static inline unsigned ADiffPoison()
{
	static unsigned lcg = 4242u;
	lcg = lcg * 1103515245u + 12345u;
	return lcg >> 8;
}
#define ADIFF_DC(lhs, val) lhs = (std::remove_reference<decltype(lhs)>::type)(ADiffPoison())
#else
#define ADIFF_DC(lhs, val)
#endif
#else
#define ADIFF_DC(lhs, val) lhs = (val)
#endif

ADIFF_TSTAT_TPL
void Align::Rectangular::ChunkComputeADiff(
	input_char_block_t &local_query,
	const ref_store_t &reference,
	adiff_row_t (&init_row_diff)[MAX_REFERENCE_LENGTH],
	idx_t &p_col_offset, idx_t ck_idx,
	idx_t query_length, idx_t reference_length,
	const bool (&col_pred)[PE_NUM],
	const adiff_s_t s_match, const adiff_s_t s_mismatch,
	const adiff_s_t k_op, const adiff_s_t k_oe, const adiff_w_t k_q, const adiff_t k_ext,
#ifdef ADIFF_LOCAL
#ifdef ADIFF_TSTAT
	const adiff_s_t s_lo, const bool last_strip, ADiffRed &red,
#else
	const adiff_s_t s_lo, adiff_h_t (&trk_h)[PE_NUM], adiff_trkc_t (&trk_pc)[PE_NUM], adiff_trkk_t (&trk_ck)[PE_NUM],
#endif
#endif
	TBF_PARAM(chunk_tbp_out))
{
	bool predicate[PE_NUM];
	bool row_pred[PE_NUM];
	char_t local_reference[PE_NUM];
	adiff_t v_reg[PE_NUM];   // PE k: V of its previous cell
#ifdef FAST_ADIFF_SHALLOW
	adiff_s_t ci_reg[PE_NUM];   // PE k: ci = v + x of its next cell (shallow cell keeps the candidate)
	adiff_s_t cd_buff[PE_NUM + 1]; // cd = u + y passed down (replaces y_buff)
#pragma HLS array_partition variable = ci_reg type = complete
#pragma HLS array_partition variable = cd_buff type = complete
#ifndef ADIFF_LOCAL
#error "FAST_ADIFF_SHALLOW is implemented for ADIFF_LOCAL only"
#endif
#endif
	adiff_t x_reg[PE_NUM];   // PE k: x of its previous cell
	bool fi_reg[PE_NUM];     // PE k: I-extend flag for its next cell
	adiff_t u_buff[PE_NUM + 1]; // [0]: row above PE 0 this wavefront; [k+1]: PE k's output of the last wavefront
	adiff_t y_buff[PE_NUM + 1];
	bool fd_buff[PE_NUM + 1];
#pragma HLS array_partition variable = predicate type = complete
#pragma HLS array_partition variable = row_pred type = complete
#pragma HLS array_partition variable = local_query type = complete
#pragma HLS array_partition variable = local_reference type = complete
#pragma HLS array_partition variable = v_reg type = complete
#pragma HLS array_partition variable = x_reg type = complete
#pragma HLS array_partition variable = fi_reg type = complete
#pragma HLS array_partition variable = u_buff type = complete
#pragma HLS array_partition variable = y_buff type = complete
#pragma HLS array_partition variable = fd_buff type = complete
#ifdef ADIFF_LOCAL
	// ADIFF_LOCAL (notes/swg_diff/NOTES.md, v3): absolute scores travel down like u. PE k outputs its absolute
	// H(i,j) = D0 + z into h_buff[k+1]; PE k+1 reads it one wavefront later as h_in = H(i, j') of the row above for its
	// next cell, and registers d0_reg = h_in (D0 of its next cell) and t_reg = max(-h_in, s_lo) (its clamp
	// candidate) -- no add on the u_in -> t path (v2 accumulated D0 += u_in, which made HLS skew the PEs one stage
	// each: depth 132). PE 0's h_in (row above the strip) comes from an accumulator over the boundary row's U values
	// (0 in strip 0, the stored row words otherwise). Trackers trk_h / trk_pc / trk_ck: AlignStatic's partitioned
	// scalar arrays (a ScorePack array is aggregated into a memory).
	// v4: every new value the cell reads is a register computed one wavefront ahead from registers:
	//   sp_reg = s' = max(s, t) of the NEXT cell (next reference char from a one-ahead shift register lr[]),
	//   and the PE below receives (D0, z) unsummed (dbuf/zbuf) and adds them itself, so no inter-PE value is
	//   computed after z (v3 sent H = D0 + z: z -> add -> h_buff made HLS skew the PEs, depth 132 at 250 MHz).
	adiff_h_t d0_reg[PE_NUM];
	adiff_s_t t_reg[PE_NUM];
	adiff_s_t sp_reg[PE_NUM];
	char_t lr[PE_NUM + 1];         // lr[k] (before this wavefront's shift) = PE k's char; after the shift = its next char
	adiff_h_t dbuf[PE_NUM + 1];    // [k+1]: PE k's D0 of the last wavefront; [0]: H of the row above PE 0, this wavefront
	adiff_s_t zbuf[PE_NUM + 1];    // [k+1]: PE k's z of the last wavefront;  [0]: 0
	adiff_h_t h_acc0 = 0;          // PE 0: running H(i-1, j) of the row above the strip
#pragma HLS array_partition variable = d0_reg type = complete
#pragma HLS array_partition variable = t_reg type = complete
#pragma HLS array_partition variable = sp_reg type = complete
#pragma HLS array_partition variable = lr type = complete
#pragma HLS array_partition variable = dbuf type = complete
#pragma HLS array_partition variable = zbuf type = complete
#ifndef ADIFF_TSTAT
#pragma HLS array_partition variable = trk_h type = complete
#pragma HLS array_partition variable = trk_pc type = complete
#pragma HLS array_partition variable = trk_ck type = complete
#endif
	const adiff_s_t t0 = s_lo > (adiff_s_t)0 ? s_lo : (adiff_s_t)0;  // t of a column-0 cell: D0 = H(i-1,-1) = 0
#ifdef FAST_TRK_BELOW
	// [dphls_swg_lean3] FAST_TRK_BELOW: PE k's cell H(i,j) = D0 + z is formed anyway by the PE below one wavefront later
	// (h_in[k+1] = dbuf[k+1] + zbuf[k+1]), so PE k's tracker compares h_in[k+1] of the NEXT wavefront (predicate and
	// wavefront index delayed by one) instead of its own D0 + z adder. One flush wavefront per strip (all cells
	// invalid, store write suppressed) updates the trackers for the strip's last wavefront. Same values, same
	// per-PE update order (strict '>', earliest wavefront first) -> same maxima and positions.
#ifndef FAST_TRK_NARROW
#error "FAST_TRK_BELOW requires FAST_TRK_NARROW"
#endif
	bool pred_d[PE_NUM];  // predicate[k] of the previous wavefront
#pragma HLS array_partition variable = pred_d type = complete
#endif
#ifdef FAST_SPFUSE
	// [dphls_swg_lean3] FAST_SPFUSE: s' = max(t, s_next) with t = max(-D0', s_lo) equals max(-D0', s_next) since
	// s_next >= s_lo, so the clamp candidate register t_reg and its compare/select go: the next cell's
	// s' = (D0' < -s_next) ? -D0' : s_next, D0' = row_pred ? h_in : 0 (before the PE's first cell of the strip
	// D0 = H(i-1,-1) = 0, t_reg = t0 = 0; after its last cell the value is never used). Narrow compare as
	// FAST_TCLAMP_NARROW (-s_next <= -s_lo <= 2^W).
#ifndef FAST_TCLAMP_NARROW
#error "FAST_SPFUSE requires FAST_TCLAMP_NARROW (s_lo <= 0 admission)"
#endif
	const ap_int<FAST_ADIFF_W + 3> ns_match = -(ap_int<FAST_ADIFF_W + 3>)s_match;
	const ap_int<FAST_ADIFF_W + 3> ns_mismatch = -(ap_int<FAST_ADIFF_W + 3>)s_mismatch;
#endif
#endif
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		predicate[k] = false;
		row_pred[k] = false;
#ifdef ADIFF_LOCAL
#ifdef FAST_MUT_DCD0
		ADIFF_DC(d0_reg[k], 0);  // mutation test only: a NEEDED init treated as don't-care
#else
		d0_reg[k] = 0;  // D0 of a column-0 cell = H(i-1,-1) = 0
#endif
		t_reg[k] = t0;
#ifdef FAST_TRK_BELOW
		pred_d[k] = false;
#endif
		ADIFF_DC(dbuf[k], 0);
		ADIFF_DC(zbuf[k], 0);
		ADIFF_DC(lr[k + 1], ZERO_CHAR);
#ifdef FAST_MUT_LBND
		v_reg[k] = (adiff_t)k_oe;  // mutation test only: left boundary V = open+extend (stock local: H(i,-1) = 0, V = 0)
#else
		v_reg[k] = 0;              // V(i,-1) = H(i,-1) - H(i-1,-1) = 0 for every row (incl. row 0: corner 0)
#endif
#elif defined(FAST_MUT_BND)
		v_reg[k] = k_ext;  // mutation test only: row 0's left boundary steps by ext (stock: open + extend)
#else
		v_reg[k] = (ck_idx == 0 && k == 0) ? (adiff_t)k_oe : k_ext;
#endif  // ADIFF_LOCAL / FAST_MUT_BND
		x_reg[k] = (adiff_t)k_oe;
#ifdef FAST_ADIFF_SHALLOW
		ci_reg[k] = (adiff_s_t)v_reg[k] + (adiff_s_t)k_oe;  // ci of the column-0 cell: V(i,-1) + x (open)
		cd_buff[k] = 0;
#endif
#ifdef FAST_MUT_FLAG
		fi_reg[k] = true;  // mutation test only: boundary I flag "extend" (stock: open wins at column -1)
#else
		fi_reg[k] = false;
#endif
		ADIFF_DC(u_buff[k], 0);
		ADIFF_DC(y_buff[k], 0);
		ADIFF_DC(fd_buff[k], false);
	}
	ADIFF_DC(u_buff[PE_NUM], 0);
	ADIFF_DC(y_buff[PE_NUM], 0);
#ifdef FAST_ADIFF_SHALLOW
	cd_buff[PE_NUM] = 0;
#endif
	ADIFF_DC(fd_buff[PE_NUM], false);
#ifdef ADIFF_LOCAL
	ADIFF_DC(dbuf[PE_NUM], 0);
	ADIFF_DC(zbuf[PE_NUM], 0);
	lr[0] = (reference_length > 0) ? (char_t)FastCharAt<REF_W, REF_WORDS>(reference, 0) : ZERO_CHAR;
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		// s' of each PE's first cell (only PE 0's is valid at wavefront 0; the others are recomputed before theirs)
#ifdef ADIFF_DCINIT
		if (k > 0)
		{
			ADIFF_DC(sp_reg[k], 0);
			continue;
		}
#endif
		const adiff_s_t s0 = (local_query[k] == lr[k]) ? s_match : s_mismatch;
		sp_reg[k] = (t0 > s0) ? t0 : s0;
	}
#endif
	bool first_col = true;

#if defined(ADIFF_LOCAL) && defined(FAST_TRK_BELOW) && !defined(FAST_MUT_NOFLUSH)
	const idx_t n_wf = reference_length + query_length - 1;  // real wavefronts; wavefront n_wf = the flush
	const idx_t n_it = reference_length + query_length;
#else
	const idx_t n_it = reference_length + query_length - 1;
#endif
#ifdef ADIFF_TSTAT
	// last strip: PE_NUM more iterations read the trackers (PE r at iteration n_it + r) into the running reduction
	// (strict '>' from PE 0: lowest PE among tied maxima, as ADiffReductionMax). No cell of these iterations is valid
	// (all rows of the strip ended), so they write neither the store (i >= n_wf) nor init_row_diff nor a tracker.
#ifdef FAST_MUT_REDN
	const idx_t n_tot = last_strip ? (idx_t)(n_it + PE_NUM - 1) : n_it;  // mutation test only: last PE never read
#else
	const idx_t n_tot = last_strip ? (idx_t)(n_it + PE_NUM) : n_it;
#endif
	adiff_h_t red_h = ADIFF_TRK_INIT;
	idx_t red_mp = 0;
	adiff_trkc_t red_pc = 0;
	adiff_trkk_t red_ck = 0;
#else
	const idx_t n_tot = n_it;
#endif
Iterating_Wavefronts:
	for (idx_t i = 0; i < n_tot; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#endif
		Align::Rectangular::MapPredicate(i, reference_length, query_length, row_pred, col_pred, predicate);
#ifdef ADIFF_LOCAL
		// one-ahead reference shift register: after this, lr[k] = PE k's char of the NEXT wavefront (ref[i+1-k])
		for (int k = PE_NUM; k > 0; k--)
		{
#pragma HLS unroll
			lr[k] = lr[k - 1];
		}
		lr[0] = (i + 1 < reference_length) ? (char_t)FastCharAt<REF_W, REF_WORDS>(reference, i + 1) : ZERO_CHAR;
#else
		Align::ShiftReference(local_reference, reference, i, reference_length);
#endif
		if (i < MAX_REFERENCE_LENGTH)
		{
#ifdef FAST_MUT_CHUNK
			if (true)  // mutation test only: later strips also take the chunk-0 boundary row
#else
			if (ck_idx == 0)
#endif
			{
#ifdef ADIFF_LOCAL
#ifdef FAST_MUT_LROW
				u_buff[0] = first_col ? (adiff_t)k_oe : (adiff_t)0;  // mutation test only: global-style row -1 corner step
#else
				u_buff[0] = 0;  // U(-1,j) = H(-1,j) - H(-1,j-1) = 0 (local boundary row of zeros, corner 0)
#endif
#else
				u_buff[0] = first_col ? (adiff_t)k_oe : k_ext;
#endif
#ifdef FAST_MUT_Y
				y_buff[0] = (adiff_t)k_op;  // mutation test only: row -1 D treated as extendable (stock: D(-1,j) = NINF)
#else
				y_buff[0] = (adiff_t)k_oe;
#endif
				fd_buff[0] = false;
#ifdef FAST_ADIFF_SHALLOW
				cd_buff[0] = (adiff_s_t)u_buff[0] + (adiff_s_t)y_buff[0];
#endif
			}
			else
			{
				const adiff_row_t w = init_row_diff[i];
#ifdef FAST_ADIFF_SHALLOW
				adiff_t ur;
				adiff_s_t cr;
				ur.range(FAST_ADIFF_W - 1, 0) = w.range(FAST_ADIFF_W - 1, 0);
				cr.range(FAST_ADIFF_W, 0) = w.range(2 * FAST_ADIFF_W, FAST_ADIFF_W);
				u_buff[0] = ur;
				cd_buff[0] = cr;
#ifdef FAST_MUT_RFLAG
				fd_buff[0] = false;
#else
				fd_buff[0] = w[2 * FAST_ADIFF_W + 1];
#endif
#else
				adiff_t ur, yr;
				ur.range(FAST_ADIFF_W - 1, 0) = w.range(FAST_ADIFF_W - 1, 0);
				yr.range(FAST_ADIFF_W - 1, 0) = w.range(2 * FAST_ADIFF_W - 1, FAST_ADIFF_W);
				u_buff[0] = ur;
				y_buff[0] = yr;
#ifdef FAST_MUT_RFLAG
				fd_buff[0] = false;  // mutation test only: drop the stored D-extend flag of the strip's last row
#else
				fd_buff[0] = w[2 * FAST_ADIFF_W];
#endif
#endif // FAST_ADIFF_SHALLOW
			}
		}
		first_col = false;
#ifdef ADIFF_LOCAL
		// PE 0's row above: H(i-1, j) = H(i-1, j-1) + U(i-1, j) (U = u_buff[0] of this wavefront; strip 0: all 0)
		{
#ifdef FAST_MUT_D0CK
			const adiff_h_t h0 = h_acc0 + (ck_idx == 0 ? (adiff_h_t)u_buff[0] : (adiff_h_t)0);  // mutation: strip row ignored
#else
			const adiff_h_t h0 = h_acc0 + (adiff_h_t)u_buff[0];
#endif
			dbuf[0] = h0;
			zbuf[0] = 0;
			if (i < reference_length)
				h_acc0 = h0;
		}
#ifdef FAST_TRK_BELOW
		adiff_h_t h_in[PE_NUM + 1];  // [PE_NUM]: H of the last PE's cell of the previous wavefront (tracker only)
		const adiff_trkc_t i_prev = (adiff_trkc_t)(i - 1);
#ifdef FAST_MUT_TRKOFF
		const adiff_trkc_t i_trk = (adiff_trkc_t)i;  // mutation test only: tracker position off by one wavefront
#else
		const adiff_trkc_t i_trk = i_prev;
#endif
#pragma HLS array_partition variable = h_in type = complete
		for (int k = 0; k <= PE_NUM; k++)
#else
		adiff_h_t h_in[PE_NUM];  // H(i-1, j) of the row above each PE's current cell (= D0 of its next cell)
#pragma HLS array_partition variable = h_in type = complete
		for (int k = 0; k < PE_NUM; k++)
#endif
		{
#pragma HLS unroll
			h_in[k] = dbuf[k] + (adiff_h_t)zbuf[k];
		}
#endif
#ifdef ADIFF_TSTAT
		bool trk_pv[PE_NUM];
		adiff_h_t trk_hv[PE_NUM];
#pragma HLS array_partition variable = trk_pv type = complete
#pragma HLS array_partition variable = trk_hv type = complete
#endif
		adiff_t u_in[PE_NUM], y_in[PE_NUM];
		bool fd_in[PE_NUM];
#ifdef FAST_ADIFF_SHALLOW
		adiff_s_t cd_in[PE_NUM];
#pragma HLS array_partition variable = cd_in type = complete
#endif
		tbp_t tbp_out[PE_NUM];
#if defined(TB_RELOC) && TB_RELOC
		bool ni_out[PE_NUM], nd_out[PE_NUM];
#pragma HLS array_partition variable = ni_out type = complete
#pragma HLS array_partition variable = nd_out type = complete
#endif
#pragma HLS array_partition variable = u_in type = complete
#pragma HLS array_partition variable = y_in type = complete
#pragma HLS array_partition variable = fd_in type = complete
#pragma HLS array_partition variable = tbp_out type = complete
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			u_in[k] = u_buff[k];
			y_in[k] = y_buff[k];
			fd_in[k] = fd_buff[k];
#ifdef FAST_ADIFF_SHALLOW
			cd_in[k] = cd_buff[k];
#endif
		}
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			adiff_t v_new, x_new, u_new, y_new;
			bool fi_new, fd_new;
			tbp_t t;
#ifdef ADIFF_LOCAL
			adiff_s_t z;
#ifdef FAST_ADIFF_SHALLOW
			adiff_s_t ci_new, cd_new;
			ADiffPESh(sp_reg[k], v_reg[k], ci_reg[k], fi_reg[k], u_in[k], cd_in[k], fd_in[k],
					  k_op, k_oe, k_q, v_new, ci_new, fi_new, u_new, cd_new, fd_new, t, z);
#if !defined(__SYNTHESIS__) && !defined(ADIFF_NO_CSIM_ASSERT)
			// csim-only cross-check on valid cells: the deep cell on (x, y) = (ci - v, cd - u) gives the same outputs and
			// x' + v' = ci', y' + u' = cd'
			if (predicate[k])
			{
				adiff_t v2, x2, u2, y2;
				bool fi2, fd2;
				tbp_t t2;
				adiff_s_t z2;
				ADiffPES(sp_reg[k], v_reg[k], (adiff_t)(ci_reg[k] - (adiff_s_t)v_reg[k]), fi_reg[k], u_in[k],
						 (adiff_t)(cd_in[k] - (adiff_s_t)u_in[k]), fd_in[k], k_op, k_oe, k_q, v2, x2, fi2, u2, y2, fd2, t2, z2);
				if (v2 != v_new || u2 != u_new || fi2 != fi_new || fd2 != fd_new || t2 != t || z2 != z ||
					(adiff_s_t)((adiff_s_t)x2 + (adiff_s_t)v2) != ci_new || (adiff_s_t)((adiff_s_t)y2 + (adiff_s_t)u2) != cd_new ||
					(int)ci_new != (fi_new ? (int)ci_reg[k] - (int)u_in[k] + (int)k_op : (int)v_new + (int)k_oe) ||
					(int)cd_new != (fd_new ? (int)cd_in[k] - (int)v_reg[k] + (int)k_op : (int)u_new + (int)k_oe))
				{
					std::fprintf(stderr, "ADIFF_SHALLOW_MISMATCH k=%d\n", k);
					std::abort();
				}
			}
#endif
#elif defined(CLK_CELLF)
			ADiffPESf(sp_reg[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
					  k_op, k_oe, k_q, v_new, x_new, fi_new, u_new, y_new, fd_new, t, z);
#if !defined(__SYNTHESIS__) && !defined(ADIFF_NO_CSIM_ASSERT) && !defined(CLK_CELLF_MUT)
			// csim-only cross-check on valid cells: the stock-form cell gives the same outputs
			if (predicate[k])
			{
				adiff_t v2, x2, u2, y2;
				bool fi2, fd2;
				tbp_t t2;
				adiff_s_t z2;
				ADiffPES(sp_reg[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
						 k_op, k_oe, k_q, v2, x2, fi2, u2, y2, fd2, t2, z2);
				if (v2 != v_new || x2 != x_new || u2 != u_new || y2 != y_new || fi2 != fi_new || fd2 != fd_new ||
					t2 != t || z2 != z)
				{
					std::fprintf(stderr, "CLK_CELLF_MISMATCH k=%d\n", k);
					std::abort();
				}
			}
#endif
#else
			ADiffPES(sp_reg[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
					 k_op, k_oe, k_q, v_new, x_new, fi_new, u_new, y_new, fd_new, t, z);
#endif
			// absolute H(i,j) = D0 + z: max tracker only (UpdatePEMaximum semantics: valid cell, strict '>')
#if !defined(FAST_TRK_BELOW) || !defined(__SYNTHESIS__)
			const adiff_h_t h_abs = d0_reg[k] + (adiff_h_t)z;
#endif
#if !defined(__SYNTHESIS__) && !defined(ADIFF_NO_CSIM_ASSERT)
			// csim-only range guard on VALID cells (invalid cells compute don't-care values that may wrap): every
			// difference must fit FAST_ADIFF_W bits and H = D0 + z must fit 16 bits and be >= 0
			if (predicate[k] && ((int)h_abs != (int)d0_reg[k] + (int)z || (int)h_abs < 0 ||
								 (int)v_new != (int)z - (int)u_in[k] || (int)u_new != (int)z - (int)v_reg[k] ||
#ifndef FAST_ADIFF_SHALLOW
								 (fi_new && (int)x_new != (int)k_op - ((int)z - ((int)v_reg[k] + (int)x_reg[k]))) ||
								 (fd_new && (int)y_new != (int)k_op - ((int)z - ((int)u_in[k] + (int)y_in[k]))) ||
#endif
								 false))
			{
				std::fprintf(stderr, "ADIFF_LOCAL_RANGE_OVERFLOW d0=%d z=%d u=%d v=%d\n", (int)d0_reg[k], (int)z, (int)u_in[k], (int)v_reg[k]);
				std::abort();
			}
#endif
#if defined(ADIFF_TSTAT)
			trk_pv[k] = pred_d[k];
			trk_hv[k] = h_in[k + 1];
			pred_d[k] = predicate[k];
#elif defined(FAST_TRK_BELOW)
			// PE k's cell of the previous wavefront: H = h_in[k+1] (formed from PE k's dbuf / zbuf outputs)
#ifdef FAST_MUT_TRK
			if (pred_d[k] && h_in[k + 1] >= trk_h[k])  // mutation test only: the last of tied maxima wins
#else
			if (pred_d[k] && h_in[k + 1] > trk_h[k])
#endif
			{
				trk_h[k] = h_in[k + 1];
				trk_pc[k] = i_trk;
				trk_ck[k] = ck_idx;
			}
			pred_d[k] = predicate[k];
#else
#ifdef FAST_MUT_TRK
			if (predicate[k] && h_abs >= trk_h[k])  // mutation test only: the last of tied maxima wins
#else
			if (predicate[k] && h_abs > trk_h[k])
#endif
			{
				trk_h[k] = h_abs;
#ifdef FAST_TRK_NARROW
				trk_pc[k] = (adiff_trkc_t)i;  // wavefront index in the strip (p_col_offset = strip base + i)
#else
				trk_pc[k] = p_col_offset;  // UpdatePEMaximum: p_col = the wavefront's p_col_offset, ck = chunk
#endif
				trk_ck[k] = ck_idx;
			}
#endif
			zbuf[k + 1] = z;           // the PE below forms H(i,j) = D0 + z itself, one wavefront later
			dbuf[k + 1] = d0_reg[k];
			// next cell (i, j+1): D0 = H(i-1, j) = h_in, t = max(-D0, s_lo); held while this PE has no valid cell
#if defined(FAST_SPFUSE)
			adiff_s_t sp_new;
			{
				const adiff_s_t s_next = (local_query[k] == lr[k]) ? s_match : s_mismatch;
#ifdef FAST_MUT_CLAMP
				sp_new = s_next;  // mutation test only: clamp at 0 disabled
#else
				const adiff_h_t h = h_in[k];
				const bool hneg = h[ADIFF_HB - 1];
				const bool hsmall = (h.range(ADIFF_HB - 1, FAST_ADIFF_W) == 0);
				const ap_int<FAST_ADIFF_W + 3> hl = (ap_int<FAST_ADIFF_W + 3>)(ap_uint<FAST_ADIFF_W>)h.range(FAST_ADIFF_W - 1, 0);
				const ap_int<FAST_ADIFF_W + 3> nsn = (local_query[k] == lr[k]) ? ns_match : ns_mismatch;
				const bool take = row_pred[k] ? (hneg || (hsmall && hl < nsn)) : ((ap_int<FAST_ADIFF_W + 3>)0 < nsn);
				adiff_s_t nh;
				nh.range(FAST_ADIFF_W, 0) = (ap_uint<FAST_ADIFF_W + 1>)(0 - (ap_uint<FAST_ADIFF_W + 1>)h.range(FAST_ADIFF_W, 0));
				if (!row_pred[k]) nh = 0;
				sp_new = take ? nh : s_next;
#endif
			}
			if (row_pred[k])
				d0_reg[k] = h_in[k];
			sp_reg[k] = sp_new;
#else
#ifdef FAST_MUT_CLAMP
			const adiff_s_t tn = s_lo;  // mutation test only: clamp at 0 disabled
#elif defined(FAST_TCLAMP_NARROW)
			// [dphls_swg_lean] the same value for EVERY 16-bit h_in without the 17-bit negate / compare: -h > s_lo
			// <=> h < -s_lo, with -s_lo in [0, 2^W] (admission: s_lo >= 2 oe - 1 >= -2^W), i.e. h negative or
			// h in [0, 2^W) with its low W bits below -s_lo; the truncated value (adiff_s_t)(-h) only depends on
			// the low W+1 bits of h.
			adiff_s_t tn;
			{
				const adiff_h_t h = h_in[k];
				const bool hneg = h[ADIFF_HB - 1];
				const bool hsmall = (h.range(ADIFF_HB - 1, FAST_ADIFF_W) == 0);
				const ap_uint<FAST_ADIFF_W + 2> nslo = (ap_uint<FAST_ADIFF_W + 2>)(-(ap_int<FAST_ADIFF_W + 2>)s_lo);
				const bool take = hneg || (hsmall && (ap_uint<FAST_ADIFF_W + 2>)h.range(FAST_ADIFF_W - 1, 0) < nslo);
				adiff_s_t nh;
				nh.range(FAST_ADIFF_W, 0) = (ap_uint<FAST_ADIFF_W + 1>)(0 - (ap_uint<FAST_ADIFF_W + 1>)h.range(FAST_ADIFF_W, 0));
				tn = row_pred[k] ? (take ? nh : s_lo) : t_reg[k];
			}
#else
			const adiff_s_t tn = row_pred[k] ? ((-h_in[k] > (adiff_h_t)s_lo) ? (adiff_s_t)(-h_in[k]) : s_lo) : t_reg[k];
#endif
			if (row_pred[k])
				d0_reg[k] = h_in[k];
			t_reg[k] = tn;
			const adiff_s_t s_next = (local_query[k] == lr[k]) ? s_match : s_mismatch;
			sp_reg[k] = (tn > s_next) ? tn : s_next;
#endif  // FAST_SPFUSE
#else
			ADiffPE(local_query[k], local_reference[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
					s_match, s_mismatch, k_op, k_oe, k_q, v_new, x_new, fi_new, u_new, y_new, fd_new, t);
#endif
			tbp_out[k] = t;
#if defined(TB_RELOC) && TB_RELOC
#if defined(TB_RELOC_MUT) && TB_RELOC_MUT == 3
			ni_out[k] = fi_reg[k];  // mutation: the cell's own (stock) flags instead of the relocated ones
			nd_out[k] = fd_in[k];
#else
			ni_out[k] = fi_new;
			nd_out[k] = fd_new;
#endif
#endif
			if (row_pred[k])
			{
				v_reg[k] = v_new;
#ifdef FAST_ADIFF_SHALLOW
				ci_reg[k] = ci_new;
#else
				x_reg[k] = x_new;
#endif
				fi_reg[k] = fi_new;
			}
			u_buff[k + 1] = u_new;
#ifdef FAST_ADIFF_SHALLOW
			cd_buff[k + 1] = cd_new;
#else
			y_buff[k + 1] = y_new;
#endif
			fd_buff[k + 1] = fd_new;
		}
#ifdef ADIFF_TSTAT
		{
			const bool red_it = (i >= n_it);
			const ap_uint<AdiffClog2(PE_NUM)> ridx = (ap_uint<AdiffClog2(PE_NUM)>)(i - n_it);
			adiff_h_t rh;
			adiff_trkc_t rpc;
			adiff_trkk_t rck;
#ifdef FAST_MUT_TSRST
			ADiffTrkStep<B>(false, trk_pv,  // mutation test only: trackers never reset (stale maxima of earlier pairs)
#else
			ADiffTrkStep<B>(ck_idx == 0 && i == 0, trk_pv,
#endif
							trk_hv, i_trk, (adiff_trkk_t)ck_idx, ridx, rh, rpc, rck);
#ifdef FAST_MUT_RED
			if (red_it && (ridx == 0 || rh >= red_h))  // mutation test only: the highest PE among tied maxima wins
#else
			if (red_it && (ridx == 0 || rh > red_h))
#endif
			{
				red_h = rh;
				red_mp = (idx_t)ridx;
				red_pc = rpc;
				red_ck = rck;
			}
		}
#endif
		if (predicate[PE_NUM - 1])
#ifdef FAST_ADIFF_SHALLOW
			init_row_diff[i - PE_NUM + 1] = ADiffPackRowSh(u_buff[PE_NUM], cd_buff[PE_NUM], fd_buff[PE_NUM]);
#else
			init_row_diff[i - PE_NUM + 1] = ADiffPackRow(u_buff[PE_NUM], y_buff[PE_NUM], fd_buff[PE_NUM]);
#endif
#if defined(TB_RELOC) && TB_RELOC
		// Flag relocation: cell (k,j) stores dir plus nI = I-flag of (k,j+1) and nD = D-flag of (k+1,j), which are
		// this cell's own fI' / fD' outputs, so the relocated word is written in the same wavefront (no delay, no
		// flush wavefront, no score read). (Last-column nI / last-row nD are real values that are never read.)
#if defined(ADIFF_LOCAL) && defined(FAST_TRK_BELOW) && !defined(FAST_MUT_NOFLUSH)
		if (i < n_wf)  // no store write on the flush wavefront
#endif
#ifdef FAST_ACHASE
		{
			// [dphls_swg_chase] to the store owner (p_col_offset is the slot-mapped physical address)
			ach_w_t cw;
			cw.addr = (ap_uint<16>)p_col_offset;
			cw.ck = (ap_uint<6>)ck_idx;
			cw.last = false;
			cw.w = TBMem::PackReloc(tbp_out, ni_out, nd_out);
			chunk_tbp_out.write(cw);
		}
#else
		TBM_WRITE(chunk_tbp_out, p_col_offset, TBMem::PackReloc(tbp_out, ni_out, nd_out));
#endif
#else
#if defined(ADIFF_LOCAL) && defined(FAST_TRK_BELOW) && !defined(FAST_MUT_NOFLUSH)
		if (i < n_wf)
#endif
		Align::ArrangeTBP(tbp_out, p_col_offset, predicate, chunk_tbp_out);
#endif
		p_col_offset++;
	}
#ifdef ADIFF_TSTAT
	if (last_strip)
	{
		red.h = red_h;
		red.mp = red_mp;
		red.pc = red_pc;
		red.ck = red_ck;
	}
#endif
}
#endif // FAST_ADIFF

void Align::UpdateDPMemSep(
	score_vec_t (&dp_mem)[PE_NUM + 1][2],
	score_vec_t (&score_in)[PE_NUM + 1])
{
#pragma HLS array_partition variable = dp_mem type = complete
#pragma HLS array_partition variable = score_in type = complete

	for (int j = 0; j < PE_NUM + 1; j++)
	{
#pragma HLS unroll
		dp_mem[j][1] = dp_mem[j][0];
		dp_mem[j][0] = score_in[j];
	}
}

void Align::PrepareScoreBuffer(
	score_vec_t (&score_buff)[PE_NUM + 1],
	const idx_t i,
	const chunk_col_scores_inf_t(&init_col_scr),
	const score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH])
{
	if (i < MAX_REFERENCE_LENGTH)
	{ // FIXME: Actually this could also be actual_reference_length
		score_buff[0] = init_row_scr[i];
	}
	// Set the computation for the 0th column
	if (i < PE_NUM)
	{
		score_buff[i + 1] = init_col_scr[i + 1];
	}
}

void Align::ArrangeTBP(
	const tbp_vec_t &tbp_in,
	const idx_t &p_col_offset,
	const bool (&predicate)[PE_NUM],
	tb_mem_t &chunk_tbp_out)
{
#pragma HLS array_partition variable = tbp_in type = complete
#pragma HLS array_partition variable = predicate type = complete
#if TB_SCHEME == 0
#pragma HLS array_partition variable = chunk_tbp_out type = cyclic factor = PRAGMA_PE_NUM dim = 1

	for (int i = 0; i < PE_NUM; i++)
	{
#pragma HLS unroll
        if (predicate[i]) chunk_tbp_out[i][p_col_offset] = tbp_in[i];
	}
#else
	// Merged schemes: one word write per wavefront (see tb_mem.h for why it is unconditional).
	TBMem::Write(chunk_tbp_out, p_col_offset, TBMem::Pack(tbp_in));
#endif
}

void Align::UpdatePEOffset(
	idx_t (&pe_offset)[PE_NUM], bool (&predicate)[PE_NUM])
{
	for (int i = 0; i < PE_NUM; i++)
	{
#pragma HLS unroll
		pe_offset[i] += (predicate[i]);
	}
}

void Align::PreserveRowScore(
	score_vec_t (&preserved_row_scr)[MAX_REFERENCE_LENGTH],
	const score_vec_t score_vec,
	const bool predicate_pe_last,
	const idx_t idx)
{
	if (predicate_pe_last)
	{
		preserved_row_scr[idx] = score_vec;
	}
}

void Align::FindMax::ReductionMaxScores(ScorePack (&packs)[PE_NUM], ScorePack &global_max, idx_t &max_pe_out)
{
	idx_t max_pe = 0;
	type_t max_score = packs[0].score;

	ReductionMax:
	for (idx_t i = 0; i < PE_NUM; i++)
	{
#ifdef FAST_MUT_RED
		if (packs[i].score >= max_score)  // mutation test only: the highest PE among tied maxima wins
#else
		if (packs[i].score > max_score)
#endif
		{
			max_score = packs[i].score;
			max_pe = i;
		}
	}
	global_max = packs[max_pe];
	max_pe_out = max_pe;
}

void Align::CopyColScore(chunk_col_scores_inf_t &init_col_scr_local, score_vec_t (&init_col_scr)[MAX_QUERY_LENGTH], idx_t idx)
{
	init_col_scr_local[0] = init_col_scr_local[PE_NUM]; // backup the last element from previous chunk

	for (int j = 0; j < PE_NUM; j++)
	{
		init_col_scr_local[j + 1] = init_col_scr[idx + j];
	}
}

void Align::PrepareLocalQuery(
	char_t (&query)[MAX_QUERY_LENGTH],
	char_t (&local_query)[PE_NUM],
	const idx_t offset)

{
	for (int i = 0; i < PE_NUM; i++)
	{
		local_query[i] = query[offset + i];
	}
}

void Align::ChunkMax(ScorePack &max, ScorePack new_scr)
{
	if (new_scr.score > max.score)
	{
		max.score = new_scr.score;
//		max.row = new_scr.row;
//		max.col = new_scr.col;
	}
}

#ifndef FAST_ACHASE  // [dphls_swg_chase] AlignStatic is replaced by AlignFillChase + TbAOwner + the decider
ADIFF_TSTAT_TPL
void Align::Rectangular::AlignStatic(
	const qry_store_t &query,
	const ref_store_t &reference,
	const idx_t query_length,
	const idx_t reference_length,
	const Penalties &penalties,
#ifdef LOCAL_TRANSITION_MATRIX
	const type_t (&transitions)[TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
	idx_t &tb_i, idx_t &tb_j
#ifndef NO_TRACEBACK
	, tb_out_t &tb_out
#ifdef FAST_TBOUT
	, idx_t &tb_len
#endif
#endif
#ifdef SCORED
	, type_t &score
#endif
#ifdef CMAKEDEBUG
	, Container &debugger
#endif
)
{
	// >>> Initialization >>>
#ifndef FAST_INIT
	score_vec_t init_col_score[MAX_QUERY_LENGTH];
#endif
#ifdef FAST_ADIFF
	adiff_row_t init_row_score[MAX_REFERENCE_LENGTH];  // {flag, y, u} of the previous strip's last row
	// penalty constants of the difference PE, computed once per alignment (struct / ABI unchanged)
	const int adiff_op = penalties.open.to_int(), adiff_ext = penalties.extend.to_int();
	const adiff_s_t adiff_s_match = ADiffS(penalties.match.to_int(), adiff_op, adiff_ext);
	const adiff_s_t adiff_s_mismatch = ADiffS(penalties.mismatch.to_int(), adiff_op, adiff_ext);
#ifdef ADIFF_LOCAL
	// local_affine: the per-step extension is `extend` (Iext = I + extend), the open/extend tie threshold is -open
	const adiff_s_t adiff_k_op = (adiff_s_t)adiff_ext;
	const adiff_w_t adiff_k_q = (adiff_w_t)(-adiff_op);
	const adiff_s_t adiff_s_lo = adiff_s_match < adiff_s_mismatch ? adiff_s_match : adiff_s_mismatch;
#ifdef ADIFF_TSTAT
	// trackers: ADiffTrkStep<B>; reduction result of the last strip (stock values if the query is empty: no strip)
	ADiffRed adiff_red;
	adiff_red.h = ADIFF_TRK_INIT;
	adiff_red.mp = 0;
	adiff_red.pc = 0;
	adiff_red.ck = 0;
#else
	// per-PE max trackers (UpdatePEMaximum / InitializeMaxScores semantics: NINF, p_col 0, ck 0), fully partitioned
	adiff_h_t adiff_trk_h[PE_NUM];
	adiff_trkc_t adiff_trk_pc[PE_NUM];
	adiff_trkk_t adiff_trk_ck[PE_NUM];
#pragma HLS array_partition variable = adiff_trk_h type = complete
#pragma HLS array_partition variable = adiff_trk_pc type = complete
#pragma HLS array_partition variable = adiff_trk_ck type = complete
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		adiff_trk_h[k] = ADIFF_TRK_INIT;
		adiff_trk_pc[k] = 0;
		adiff_trk_ck[k] = 0;
	}
#endif
#else
	const adiff_s_t adiff_k_op = (adiff_s_t)adiff_op;
	const adiff_w_t adiff_k_q = (adiff_w_t)(-adiff_ext);
#endif
	const adiff_s_t adiff_k_oe = (adiff_s_t)(adiff_op + adiff_ext);
	const adiff_t adiff_k_ext = (adiff_t)adiff_ext;
#else
	score_vec_t init_row_score[MAX_REFERENCE_LENGTH];
#endif
#ifndef NO_TRACEBACK
#if defined(TB_LP) && TB_LP
	tb_word_t lp_stage[LP_SDEPTH];                    // staging (one chunk, address order flips per chunk)
	lp_pres_t lp_pres[LP_NENC * LP_NWMAX];            // presence bitmap + record start, per encoded word
	lp_ckpt_t lp_ckpt[LP_NENC * LP_NCKPT];            // Z line every LP_G words
	lp_line_t lp_z[LP_ZLINES];                        // live bytes
	LPAff::EncState lp_enc;
	LPAff::EncInit(lp_enc);
#elif defined(TB_XBITS)
	tb_mmem_t tbp_matrix;   // [dphls_affine_lean3] split store: main (URAM) + sidecar (BRAM), tb_mem.h
	tb_xmem_t tbp_matrix_x;
#else
	tb_mem_t tbp_matrix;
#endif
#endif
	bool col_pred[PE_NUM];
#ifdef FAST_CHUNK
#pragma HLS array_partition variable = col_pred type = complete
#endif

#pragma HLS bind_storage variable = init_row_score type = ram_t2p impl = bram
#if !defined(NO_TRACEBACK) && defined(TB_LP) && TB_LP
#pragma HLS bind_storage variable = lp_stage type = ram_2p impl = uram
#pragma HLS bind_storage variable = lp_z type = ram_t2p impl = uram
#if defined(LP_PRES_BRAM) && LP_PRES_BRAM
#pragma HLS bind_storage variable = lp_pres type = ram_2p impl = bram
#else
#pragma HLS bind_storage variable = lp_pres type = ram_2p impl = uram
#endif
#pragma HLS bind_storage variable = lp_ckpt type = ram_2p impl = lutram
#ifndef __SYNTHESIS__
	LPAff::Stats().push_back(LPAff::Rec{0, 0, 0, 0, 0, 0, 0});
#endif
#elif !defined(NO_TRACEBACK)
#if TB_SCHEME == 0
#pragma HLS array_partition variable = tbp_matrix type = cyclic factor = PRAGMA_PE_NUM dim = 1
#elif defined(TB_PORT_BITS)
	// E6: one physical write port; forbid HLS from auto-partitioning the memory into more ports.
#pragma HLS array_partition variable = tbp_matrix off = true
#endif
#if defined(FAST_ATBWIN)
	// [dphls_swg_fast] two ports: fill writes on one, the streaming reader (tb_awin.h) reads words 2a and 2a+1 per cycle
#if TB_IMPL != 2
#error "FAST_ATBWIN expects the URAM store (TB_IMPL=2)"
#endif
#pragma HLS bind_storage variable = tbp_matrix type = ram_2p impl = uram latency = 3
#ifdef TB_XBITS
#pragma HLS bind_storage variable = tbp_matrix_x type = ram_2p impl = bram latency = 2
#endif
#elif TB_IMPL == 1
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = bram
#elif TB_IMPL == 2 && defined(TB_II) && TB_II == 2
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = uram latency = 2
#elif TB_IMPL == 2
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = uram
#elif TB_IMPL == 3
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = lutram
#endif
#endif 

#ifdef LOCAL_TRANSITION_MATRIX
	type_t local_transitions[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE];
#pragma HLS array_partition variable = local_transitions type = complete dim = 1
#pragma HLS bind_storage variable = local_transitions type = ram_1p impl = bram
	// fill out the local transition matrix
	for (idx_t i = 0; i < TRANSITION_MATRIX_SIZE; i++)
	{
		for (idx_t j = 0; j < TRANSITION_MATRIX_SIZE; j++)
		{
			for (idx_t k = 0; k < PE_NUM; k++)
			{
#pragma HLS unroll
				local_transitions[k][i][j] = transitions[i][j];
			}
		}
	}
#endif


#ifdef CMAKEDEBUG
#ifndef NO_TRACEBACK
	// initialize tbp_matrix with TB_PH
	for (int i = 0; i < PE_NUM; i++)
	{
		for (int j = 0; j < TBMEM_SIZE; j++)
		{
#if TB_SCHEME == 0
			tbp_matrix[i][j] = tbp_t(0);
#endif
		}
	}
#endif
#endif

    idx_t p_cols;

	// Declare and initialize maximum scores.
	ScorePack maximum;
	ScorePack local_max[PE_NUM];

#pragma HLS aggregate variable=local_max

#ifndef FAST_INIT
	ALIGN_TYPE::InitializeScores(init_col_score, init_row_score, penalties);
#endif
	// FAST_INIT: no init loops. Chunk 0 takes its row scores from an accumulator in ChunkCompute (later chunks
	// read the row preserved by PreserveRowScore, as before); column scores come from accumulators below.
	ALIGN_TYPE::InitializeMaxScores(local_max, query_length, reference_length);

	char_t local_query[PE_NUM];
	chunk_col_scores_inf_t local_init_col_score;
	local_init_col_score[PE_NUM] = score_vec_t(0); // Always initialize the upper left cornor to 0
#ifdef FAST_CHUNK
	score_vec_t col_carry = score_vec_t(0); // column score of the row above the current chunk (corner)
#endif
#ifdef FAST_INIT
	FastInitAcc col_acc; // column init scores (kernel hooks), persistent across chunks
	FastInitReset(col_acc, penalties);
#endif

#if !defined(NO_TRACEBACK) && defined(TB_LP) && TB_LP
	const idx_t lp_last = (query_length - 1) / PE_NUM; // index of the last chunk (never encoded; staged ascending)
#endif
Iterating_Chunks:
	for (idx_t i = 0, ic = 0, p_col_offsets = 0; i < query_length; i += PE_NUM, ic++, p_col_offsets += (MAX_REFERENCE_LENGTH+PE_NUM-1))
	{
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = CK_NUM max = CK_NUM
#endif
		idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);

#if defined(FAST_CHUNK)
		Align::PrepareLocalsChunk<PE_NUM>(query, local_query, col_pred, local_query_length, i);
#elif defined(FAST_INIT)
		Align::PrepareLocalsFast<PE_NUM>(query, local_query, col_acc, penalties, local_init_col_score, col_pred, local_query_length, i);
#elif defined(FAST_IO)
		Align::PrepareLocalsFast<PE_NUM>(query, local_query, init_col_score, local_init_col_score, col_pred, local_query_length, i);
#else
		Align::PrepareLocals<PE_NUM>(query, local_query, init_col_score, local_init_col_score, col_pred, local_query_length, i); // Prepare the local query and the local column scores
#endif

        p_cols = p_col_offsets;

#if defined(FAST_ADIFF) && defined(ADIFF_TSTAT)
		Align::Rectangular::ChunkComputeADiff<B>(local_query, reference, init_row_score, p_cols, ic, local_query_length,
			reference_length, col_pred, adiff_s_match, adiff_s_mismatch, adiff_k_op, adiff_k_oe, adiff_k_q, adiff_k_ext,
			adiff_s_lo, (bool)(query_length - i <= (idx_t)PE_NUM), adiff_red,
			TBM_ARG(tbp_matrix));
#elif defined(FAST_ADIFF)
		Align::Rectangular::ChunkComputeADiff(local_query, reference, init_row_score, p_cols, ic, local_query_length,
			reference_length, col_pred, adiff_s_match, adiff_s_mismatch, adiff_k_op, adiff_k_oe, adiff_k_q, adiff_k_ext,
#ifdef ADIFF_LOCAL
			adiff_s_lo, adiff_trk_h, adiff_trk_pc, adiff_trk_ck,
#endif
			TBM_ARG(tbp_matrix));
#else
		Align::Rectangular::ChunkCompute(
			i,
			local_query,
			reference,
			local_init_col_score,
			init_row_score,
#ifdef FAST_CHUNK
#ifndef FAST_INIT
			init_col_score,
#else
			col_acc,
#endif
			col_carry,
#endif
			p_cols, ic,
			query_length,
			local_query_length,
			reference_length,
			col_pred,
			penalties,
#ifdef LOCAL_TRANSITION_MATRIX
			local_transitions,
#endif
			local_max
#ifndef NO_TRACEBACK
#if defined(TB_LP) && TB_LP
			, lp_stage, (int)((lp_last - ic) & 1), lp_enc, (ic > 0 ? (int)(ic - 1) : 0) * LP_NWMAX, (ic > 0 ? (int)(ic - 1) : 0) * LP_NCKPT,
			lp_pres, lp_ckpt, lp_z
#else
			, tbp_matrix
#endif
#endif
#ifdef CMAKEDEBUG
			, debugger
#endif
		);
#endif // FAST_ADIFF

	}
	
    idx_t max_pe;
#if defined(FAST_ADIFF) && defined(ADIFF_TSTAT)
	{
		const bool none = (adiff_red.h == ADIFF_TRK_INIT);  // no valid cell: stock NINF, p_col 0, ck 0, PE 0
#if ADIFF_HB >= 16
		maximum.score = (type_t)adiff_red.h.to_int();
#else
		maximum.score = none ? (type_t)NINF : (type_t)adiff_red.h.to_int();
#endif
		maximum.ck = none ? (idx_t)0 : (idx_t)adiff_red.ck;
		maximum.p_col = maximum.ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) + (none ? (idx_t)0 : (idx_t)adiff_red.pc);
		max_pe = adiff_red.mp;
	}
#elif defined(FAST_ADIFF) && defined(ADIFF_LOCAL)
	// ReductionMaxScores on the partitioned trackers: strict '>' from PE 0 (lowest PE wins ties)
	{
		idx_t mp = 0;
		adiff_h_t ms = adiff_trk_h[0];
	ADiffReductionMax:
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS pipeline II = 1
#ifdef FAST_MUT_RED
			if (adiff_trk_h[k] >= ms)  // mutation test only: the highest PE among tied maxima wins
#else
			if (adiff_trk_h[k] > ms)
#endif
			{
				ms = adiff_trk_h[k];
				mp = k;
			}
		}
#if ADIFF_HB >= 16
		maximum.score = (type_t)ms.to_int();
#else
		maximum.score = (ms == ADIFF_TRK_INIT) ? (type_t)NINF : (type_t)ms.to_int();  // no valid cell: stock NINF
#endif
#ifdef FAST_TRK_NARROW
		maximum.ck = (idx_t)adiff_trk_ck[mp];
		maximum.p_col = maximum.ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) + (idx_t)adiff_trk_pc[mp];
#else
		maximum.p_col = adiff_trk_pc[mp];
		maximum.ck = adiff_trk_ck[mp];
#endif
		max_pe = mp;
	}
#else
	Align::FindMax::ReductionMaxScores(local_max, maximum, max_pe);
#endif

	// >>> Traceback >>>
	tb_i = maximum.ck * PE_NUM + max_pe;
	tb_j = maximum.p_col - maximum.ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) - max_pe;

#ifdef CMAKEDEBUG
	// print tracevack start idx
	cout << "Traceback start idx: " << tb_i << " " << tb_j << endl;
	cout << "Traceback start chunk:" << maximum.ck << endl;
	cout << "Traceback start idx physical: " << maximum.ck << " " << max_pe << " " << maximum.p_col << endl;
#endif

#ifdef SCORED
	score = maximum.score;
#endif

#ifndef NO_TRACEBACK
#if defined(TB_LP) && TB_LP
	LPAff::EncFlush(lp_enc, lp_z);
#ifndef __SYNTHESIS__
	LPAff::Stats().back().zbits = (long)(lp_enc.zl > 0 ? (int)lp_enc.zl - (lp_enc.lvl > 0 ? 1 : 0) : 0) * LP_LW + (int)lp_enc.lvl;
	LPAff::Stats().back().zlines = (int)lp_enc.zl;
	LPAff::Stats().back().pres_words = (long)maximum.ck * (reference_length + PE_NUM - 1);
	LPAff::Stats().back().ovf = lp_enc.ovf ? 1 : 0;
#endif
	if (lp_enc.ovf)
	{
		// Z budget exceeded: no traceback; the host recomputes this pair (fallback path).
		tb_i = -1;
		tb_j = -1;
		tb_out[0] = AL_END;
#ifdef FAST_TBOUT
		tb_len = 1;
#endif
	}
	else
	{
		LPAff::TracebackLP(lp_stage, lp_pres, lp_ckpt, lp_z, tb_out, maximum.ck, max_pe,
						   maximum.p_col - maximum.ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1), tb_i, tb_j, reference_length
#ifdef FAST_TBOUT
						   , tb_len
#endif
						   );
	}
#elif defined(FAST_TBOUT) && FAST_TBOUT == 3
	Traceback::TracebackFixedSizePacked<MAX_REFERENCE_LENGTH>(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j, tb_len);
#elif defined(FAST_ATBWIN)
	TbAWin::TracebackAWin(TBM_ARG(tbp_matrix), tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j, tb_len);
#else
	Traceback::TracebackFixedSize<MAX_REFERENCE_LENGTH>(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j
#ifdef FAST_TBOUT
		, tb_len
#endif
	);
#endif
#endif

}

#endif // !FAST_ACHASE

#ifdef CLK_COLPRED_MUT
#define CLK_COLPRED_MUT_ON 1
#else
#define CLK_COLPRED_MUT_ON 0
#endif
#ifdef FAST_ACHASE
#if !defined(FAST_ADIFF) || !defined(ADIFF_TSTAT) || !defined(FAST_ATBWIN) || !defined(ATBWIN_FLAT2) || !defined(FAST_KB) || !defined(FAST_INST) || defined(SCORED) || !(defined(TB_RELOC) && TB_RELOC)
#error "FAST_ACHASE: FAST_ADIFF + ADIFF_TSTAT + TB_RELOC + FAST_ATBWIN (FLAT2) + FAST_KB + FAST_INST, no SCORED"
#endif
#ifdef SWG_MERGED_STRIPS
#if !defined(ADIFF_LOCAL) || !defined(FAST_TRK_BELOW) || !defined(FAST_SPFUSE) || !defined(FAST_TCLAMP_NARROW) || defined(FAST_ADIFF_SHALLOW) || !defined(CLK_COLPRED)
#error "SWG_MERGED_STRIPS needs the SWG-long chip set: ADIFF_LOCAL, FAST_TRK_BELOW, FAST_SPFUSE, FAST_TCLAMP_NARROW, CLK_COLPRED, no FAST_ADIFF_SHALLOW"
#endif
#if defined(FAST_MUT_TRK) || defined(FAST_MUT_TSRST) || defined(FAST_MUT_RED) || defined(FAST_MUT_REDN) || defined(FAST_MUT_CHUNK) || defined(FAST_MUT_LROW) || defined(FAST_MUT_Y) || defined(FAST_MUT_RFLAG) || defined(FAST_MUT_D0CK) || defined(FAST_MUT_TRKOFF) || defined(FAST_MUT_NOFLUSH) || defined(FAST_MUT_DCD0) || defined(FAST_MUT_LBND) || defined(FAST_MUT_FLAG) || defined(FAST_MUT_CLAMP) || defined(ACHASE_MUT_FMAP) || defined(CLK_COLPRED_MUT)
#error "SWG_MERGED_STRIPS: the per-strip loop's fill mutants are not ported (use the SWG_MS_MUT_* mutants)"
#endif
// Strip period floor: strip s writes init_row_diff column j at iteration s * P + j + PE - 1 and strip s + 1 reads it at
// (s + 1) * P + j; the dependence pragma hides this RAW, so P - PE + 1 must stay well above the loop depth.
#ifndef SWG_MS_RDM
#define SWG_MS_RDM 32
#endif
static_assert(PE_NUM + SWG_MS_RDM <= MAX_REFERENCE_LENGTH, "SWG_MERGED_STRIPS: PE + SWG_MS_RDM must not exceed L");
static_assert((MAX_REFERENCE_LENGTH & (MAX_REFERENCE_LENGTH - 1)) == 0, "SWG_MERGED_STRIPS: L must be a power of two");
static_assert((CK_NUM & (CK_NUM - 1)) == 0, "SWG_MERGED_STRIPS: CK_NUM must be a power of two");
static_assert(QRY_W == PE_NUM, "SWG_MERGED_STRIPS: one query word per strip");
static constexpr int MS_CKLG = AdiffClog2(CK_NUM);  // a constant (HLS rejects the recursive call at run time)

// ADiffTrkStep with the global loop iteration as the position (no strip register: the strip is rebuilt from the
// position, the PE and P after the reduction). Same update rule (valid cell of the previous iteration, strict '>').
template <int B>
void ADiffTrkStepM(const bool rst, const bool (&pv)[PE_NUM], const adiff_h_t (&hv)[PE_NUM], const ms_t_t t_trk,
				   const ap_uint<AdiffClog2(PE_NUM)> ridx, adiff_h_t &rh, ms_t_t &rpt)
{
#pragma HLS inline off
#pragma HLS pipeline II = 1
#pragma HLS array_partition variable = pv type = complete
#pragma HLS array_partition variable = hv type = complete
	static adiff_h_t th[PE_NUM];
	static ms_t_t tp[PE_NUM];
#pragma HLS array_partition variable = th type = complete
#pragma HLS array_partition variable = tp type = complete
#ifndef __SYNTHESIS__
	if (rst)
	{
		static unsigned lcg = 1991u + B;
		for (int k = 0; k < PE_NUM; k++)
		{
			lcg = lcg * 1103515245u + 12345u;
			tp[k] = (ms_t_t)(lcg >> 7);
		}
	}
#endif
	rh = th[ridx];
	rpt = tp[ridx];
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		if (rst)
			th[k] = ADIFF_TRK_INIT;
		else if (pv[k] && hv[k] > th[k])
		{
			th[k] = hv[k];
			tp[k] = t_trk;
		}
	}
}

/*
 * [dphls_swg_ms] SWG_MERGED_STRIPS (notes/swg_ms/NOTES.md): ChunkComputeADiff over ALL strips of one alignment in one
 * II=1 loop. Strip s starts at global iteration s * P, P = max(rl, PE + SWG_MS_RDM) <= L. PE k at iteration t works on
 * strip floor((t - k) / P), column (t - k) mod P (the last strip runs on past P), so every per-PE control is a shift
 * register driven at PE 0 by its local wavefront w0 (= its column): rp (valid column), kp (the next column continues
 * the strip; else v / x / fI / D0 restart at the column-0 values and s' takes the column-0 form), nx (the next strip's
 * query char and row mask load; one PE further for the row mask).
 *
 * Store layout: the per-strip loop wrote strip s's wavefront w (0 <= w < rl + PE - 1) at slot(s) * WPS + w. When P = rl
 * the wavefronts P .. P + PE - 2 of strip s (its tail, high PEs) run in the same iterations as the wavefronts
 * 0 .. PE - 2 of strip s + 1 (its head, low PEs), so the word of that iteration holds valid cells of both strips in
 * disjoint PEs. It is written ONCE, at strip s's tail address slot(s) * WPS + P + w': the head wavefronts w' < PE - 1 of
 * every strip s + 1 >= 1 live in slot(s) at offset P + w' (<= L + PE - 2 < WPS). Each cell of the word is either a
 * valid cell of its strip at its own address or an invalid cell (column < 0 or >= rl) that no traceback reads. So the
 * store address of iteration t is a counter that steps by one and jumps once per strip s >= 1, at w0 = PE - 1, to
 * slot(s) * WPS + PE - 1. The owner maps a read of strip c >= 1, wavefront w < PE - 1 to the relocated word
 * (TbAWin::OwnRead, with P of the traced batch).
 * Grants: grant 0 before the loop; grant s >= 1 (blocking) at w0 = PE - 2 of strip s, the iteration before its first
 * write into slot(s); the token feeds the slot base (data dependence, as the per-strip loop's ic_g). The relocated head
 * words go to slot(s - 1), already granted. The traceback reads slot(q) only at strip q and at strip q + 1 (its
 * relocated head), and the owner grants fill strip j (slot of traceback strip q = CKM - j) only once the traceback's
 * strip is < q, so the owner's grant rule is unchanged. csim: every word carries its slot's strip (ck) for the owner's
 * interlock model (head words: s - 1).
 * Tracker: the per-PE maxima keep the global iteration of the cell; after the PE-iteration reduction (PE r read at
 * iteration T_last + rl + 1 + r, after its last update) the strip is floor((t - PE) / P) and the in-strip wavefront
 * t - strip * P: the same cell and tie order as the per-strip loop (each PE sees its cells in the same order).
 * Mutants: SWG_MS_MUT_CK (body words of strip s >= 1 tagged with strip s - 1: csim interlock), SWG_MS_MUT_RELOC (head
 * words written to their old place, not relocated), SWG_MS_MUT_RST (v not restarted at a strip switch;
 * v1 mutated x instead and was not caught: with extend < 0 a column-0 I stays below 0 and never wins under the local clamp),
 * SWG_MS_MUT_RED (reduction one iteration early); SWG_MS_MUT_OWN in tb_awin.h (owner does not relocate).
 */
template <int B>
void Align::Rectangular::ChunkComputeMergedA(const qry_store_t &query, const ref_store_t &reference,
											 const idx_t query_length, const idx_t reference_length, const bool par,
											 const adiff_s_t s_match, const adiff_s_t s_mismatch, const adiff_s_t k_op,
											 const adiff_s_t k_oe, const adiff_w_t k_q, const adiff_s_t s_lo,
											 ach_wq_t &wq, hls::stream<ap_uint<1>> &gq, ap_uint<6> &n_gr,
											 ADiffRedM &red, ms_p_t &p_out)
{
#pragma HLS inline off
	adiff_row_t ird[MAX_REFERENCE_LENGTH];  // {flag, y, u} of strip s's last row, by column (read by strip s + 1)
#pragma HLS bind_storage variable = ird type = ram_s2p impl = bram

	char_t lq_reg[PE_NUM];   // PE k: query char of its strip (for s' of its NEXT cell)
	bool cp_reg[PE_NUM];     // PE k: its row of its current strip is a query row
	bool lmask[PE_NUM];      // k < rows of the last strip
	bool rp_sr[PE_NUM];      // PE k: current column valid (0 <= j < rl)
	bool kp_sr[PE_NUM];      // PE k: next column continues the strip (j + 1 < rl)
	bool nx_sr[PE_NUM + 1];  // [k]: PE k's next-next cell is column 0 of the next strip (load lq); [k+1]: load cp
	adiff_t v_reg[PE_NUM];
	adiff_t x_reg[PE_NUM];
	bool fi_reg[PE_NUM];
	adiff_t u_buff[PE_NUM + 1];
	adiff_t y_buff[PE_NUM + 1];
	bool fd_buff[PE_NUM + 1];
	adiff_h_t d0_reg[PE_NUM];
	adiff_s_t sp_reg[PE_NUM];
	char_t lr[PE_NUM + 1];
	adiff_h_t dbuf[PE_NUM + 1];
	adiff_s_t zbuf[PE_NUM + 1];
	bool pred_d[PE_NUM];
#pragma HLS array_partition variable = lq_reg type = complete
#pragma HLS array_partition variable = cp_reg type = complete
#pragma HLS array_partition variable = lmask type = complete
#pragma HLS array_partition variable = rp_sr type = complete
#pragma HLS array_partition variable = kp_sr type = complete
#pragma HLS array_partition variable = nx_sr type = complete
#pragma HLS array_partition variable = v_reg type = complete
#pragma HLS array_partition variable = x_reg type = complete
#pragma HLS array_partition variable = fi_reg type = complete
#pragma HLS array_partition variable = u_buff type = complete
#pragma HLS array_partition variable = y_buff type = complete
#pragma HLS array_partition variable = fd_buff type = complete
#pragma HLS array_partition variable = d0_reg type = complete
#pragma HLS array_partition variable = sp_reg type = complete
#pragma HLS array_partition variable = lr type = complete
#pragma HLS array_partition variable = dbuf type = complete
#pragma HLS array_partition variable = zbuf type = complete
#pragma HLS array_partition variable = pred_d type = complete

	const idx_t rl = reference_length;
	const ap_uint<7> n_ck = (ap_uint<7>)((query_length + PE_NUM - 1) / PE_NUM);
	const idx_t lq_last = query_length - (idx_t)(n_ck - 1) * PE_NUM;  // rows of the last strip, 1..PE
	const ms_p_t P = (rl > (idx_t)(PE_NUM + SWG_MS_RDM)) ? (ms_p_t)rl : (ms_p_t)(PE_NUM + SWG_MS_RDM);
	ms_t_t T_last = 0;  // (n_ck - 1) * P, shift-add (n_ck - 1 < CK_NUM)
	{
		const ap_uint<7> nm = n_ck - 1;
		for (int b = 0; b < MS_CKLG; b++)
		{
#pragma HLS unroll
			if (nm[b]) T_last += (ms_t_t)P << b;
		}
	}
#ifdef SWG_MS_MUT_RED
	const ms_t_t t_red0 = T_last + (ms_t_t)rl;  // mutation test only: reduction one iteration early
#else
	const ms_t_t t_red0 = T_last + (ms_t_t)rl + 1;  // PE r's tracker is read at t_red0 + r (after its last update)
#endif
	const ms_t_t n_tot = t_red0 + PE_NUM;
	const ms_t_t n_st = T_last + (ms_t_t)rl + (ms_t_t)lq_last - 1;  // store words: iterations t < n_st

	const adiff_s_t t0 = s_lo > (adiff_s_t)0 ? s_lo : (adiff_s_t)0;
	const ap_int<FAST_ADIFF_W + 3> ns_match = -(ap_int<FAST_ADIFF_W + 3>)s_match;
	const ap_int<FAST_ADIFF_W + 3> ns_mismatch = -(ap_int<FAST_ADIFF_W + 3>)s_mismatch;
	{
		const qry_word_t q0 = query[0];
		const bool big = lq_last >= (idx_t)PE_NUM;
		const ap_uint<AdiffClog2(PE_NUM)> rlo = (ap_uint<AdiffClog2(PE_NUM)>)lq_last;
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			lq_reg[k] = q0.range(2 * k + 1, 2 * k);
			lmask[k] = big || ((ap_uint<AdiffClog2(PE_NUM) + 1>)k < (ap_uint<AdiffClog2(PE_NUM) + 1>)rlo);
			cp_reg[k] = (n_ck > 1) || lmask[k];
			rp_sr[k] = false;
			kp_sr[k] = false;
			nx_sr[k] = false;
			pred_d[k] = false;
			if (k == 0)
			{
				d0_reg[k] = 0;
				v_reg[k] = 0;
				x_reg[k] = (adiff_t)k_oe;
				fi_reg[k] = false;
			}
			else
			{
				// v2: no loop-entry value (kp = false in every iteration before PE k's first cell writes the column-0
				// values), so no loop-init mux on the x / v recurrences
				ADIFF_DC(d0_reg[k], 0);
				ADIFF_DC(v_reg[k], 0);
				ADIFF_DC(x_reg[k], 0);
				ADIFF_DC(fi_reg[k], false);
			}
			ADIFF_DC(dbuf[k], 0);
			ADIFF_DC(zbuf[k], 0);
			ADIFF_DC(lr[k + 1], ZERO_CHAR);
			ADIFF_DC(u_buff[k], 0);
			ADIFF_DC(y_buff[k], 0);
			ADIFF_DC(fd_buff[k], false);
			if (k > 0)
				ADIFF_DC(sp_reg[k], 0);
		}
#ifndef __SYNTHESIS__
		for (int k = 0; k < PE_NUM; k++)
			if (lmask[k] != ((idx_t)k < lq_last))
			{
				std::fprintf(stderr, "SWG_MS lmask mismatch k=%d lq_last=%d\n", k, (int)lq_last);
				std::abort();
			}
#endif
		nx_sr[PE_NUM] = false;
		ADIFF_DC(u_buff[PE_NUM], 0);
		ADIFF_DC(y_buff[PE_NUM], 0);
		ADIFF_DC(fd_buff[PE_NUM], false);
		ADIFF_DC(dbuf[PE_NUM], 0);
		ADIFF_DC(zbuf[PE_NUM], 0);
		lr[0] = (rl > 0) ? (char_t)FastCharAt<REF_W, REF_WORDS>(reference, 0) : ZERO_CHAR;
		const adiff_s_t sc0 = (lq_reg[0] == lr[0]) ? s_match : s_mismatch;
		sp_reg[0] = (t0 > sc0) ? t0 : sc0;
	}
#if LCLK_SPT
	// [LCLK_SPT] PE k >= 1: s_next and -s_next of its next cell, formed one iteration ahead from the query char it will
	// hold and the reference char PE k - 1 holds now (lr[k] after the next shift = lr[k - 1] now)
	adiff_s_t snx[PE_NUM];
	ap_int<FAST_ADIFF_W + 3> nsnx[PE_NUM];
#pragma HLS array_partition variable = snx type = complete
#pragma HLS array_partition variable = nsnx type = complete
	for (int k = 1; k < PE_NUM; k++)
	{
#pragma HLS unroll
		const bool eq = (lq_reg[k] == lr[k - 1]);
		snx[k] = eq ? s_match : s_mismatch;
		nsnx[k] = eq ? ns_match : ns_mismatch;
	}
	snx[0] = 0;
	nsnx[0] = 0;
#ifndef __SYNTHESIS__
	bool spd[PE_NUM];  // csim: PE k's s' differs from the base form (allowed only when its next cell is invalid)
	for (int k = 0; k < PE_NUM; k++)
		spd[k] = false;
#endif
#endif
	adiff_h_t h_acc0 = 0;

	// grant of strip 0: its token feeds the first address (no write before the read)
#ifdef __SYNTHESIS__
	const ap_uint<1> g_tok0 = gq.read();
#else
	const ap_uint<1> g_tok0 = 1;
#endif
	n_gr = 1;
	ap_uint<16> bb = par ? (ap_uint<16>)(ACH_CKM * ACH_WPS) : (ap_uint<16>)0;  // slot base of the newest strip
	ap_uint<16> wa = bb + (ap_uint<16>)(g_tok0 ^ 1);  // store address of this iteration's word
	ap_uint<6> wck = 0;                              // csim interlock tag: strip owning the word's slot
	ap_uint<7> s0 = 0;                               // newest strip (at PE 0)
	ap_uint<13> w0 = 0;                              // PE 0's column in strip s0
	ms_p_t jo = P - (ms_p_t)(PE_NUM - 1);            // column of PE PE-1 (init_row_diff write)
	qry_word_t qd = query[1 & (CK_NUM - 1)];         // query word of strip s0 + 1
	bool qd_last = (n_ck == 2);                      // strip s0 + 1 is the last strip
	adiff_h_t red_h = ADIFF_TRK_INIT;
	idx_t red_mp = 0;
	ms_t_t red_pt = 0;
#if LCLK_RED
	// [LCLK_RED] the tracker read of the previous iteration (compared one iteration later; the last after the loop)
	bool rd_v = false;
	ap_uint<AdiffClog2(PE_NUM)> rd_i = 0;
	adiff_h_t rd_h = 0;
	ms_t_t rd_p = 0;
#endif
#if LCLK_TRST
	bool trst = true;  // [LCLK_TRST] first iteration (tracker reset) as a register
#endif
#if LCLK_CTL
	// [LCLK_CTL] query-word load of this iteration (base: w0 == PE && more), its last flag and address, all formed one
	// iteration ahead (w0 + 1 == PE implies no strip switch, so s0 and more do not change in between)
	bool qld = false;
	bool qdl = false;
	ap_uint<7> qa = (ap_uint<7>)(1 & (CK_NUM - 1));
#endif

Iterating_Merged:
	for (ms_t_t t = 0; t < n_tot; t++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = ird type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = CK_NUM * MAX_REFERENCE_LENGTH + PE_NUM + 1 max = CK_NUM * MAX_REFERENCE_LENGTH + PE_NUM + 1
#endif
		// grant of strip s0 >= 1, in the iteration before its first word in its own slot (w0 = PE - 1); first in the
		// body (stream accesses keep program order; the token only feeds the next iteration's address)
		const bool gr_it = (s0 != 0) && (w0 == (ap_uint<13>)(PE_NUM - 2));
		ap_uint<1> g_tok = 1;
#ifdef __SYNTHESIS__
		if (gr_it)
		{
			g_tok = gq.read();
			n_gr++;
		}
#else
		if (gr_it)
			n_gr++;
#endif
		const bool more = (s0 + 1 < n_ck);
		const bool sw = more && (w0 + 1 == P);  // the next iteration starts strip s0 + 1 at PE 0
		const ap_uint<13> w0n = sw ? (ap_uint<13>)0 : (ap_uint<13>)(w0 + 1);
		Utils::Array::ShiftRight(rp_sr, (bool)(w0 < rl));
		Utils::Array::ShiftRight(kp_sr, (bool)(w0 + 1 < rl));
		Utils::Array::ShiftRight(nx_sr, (bool)(more && (w0 + 2 == P)));
		// one-ahead reference chars: after this, lr[k] = the char of PE k's next cell
		for (int k = PE_NUM; k > 0; k--)
		{
#pragma HLS unroll
			lr[k] = lr[k - 1];
		}
		lr[0] = (w0n < rl) ? (char_t)FastCharAt<REF_W, REF_WORDS>(reference, (int)(w0n & (MAX_REFERENCE_LENGTH - 1))) : ZERO_CHAR;
		// PE 0: the row above (strip 0: local boundary row; else strip s0 - 1's last row, column w0)
		{
			const adiff_row_t wr = ird[w0 & (MAX_REFERENCE_LENGTH - 1)];
			adiff_t ur, yr;
			ur.range(FAST_ADIFF_W - 1, 0) = wr.range(FAST_ADIFF_W - 1, 0);
			yr.range(FAST_ADIFF_W - 1, 0) = wr.range(2 * FAST_ADIFF_W - 1, FAST_ADIFF_W);
			const bool s_first = (s0 == 0);
			u_buff[0] = s_first ? (adiff_t)0 : ur;
			y_buff[0] = s_first ? (adiff_t)k_oe : yr;
			fd_buff[0] = s_first ? false : (bool)wr[2 * FAST_ADIFF_W];
			const adiff_h_t h0 = (w0 == 0 ? (adiff_h_t)0 : h_acc0) + (adiff_h_t)u_buff[0];
			dbuf[0] = h0;
			zbuf[0] = 0;
			if (w0 < rl)
				h_acc0 = h0;
		}
		adiff_h_t h_in[PE_NUM + 1];
#pragma HLS array_partition variable = h_in type = complete
		for (int k = 0; k <= PE_NUM; k++)
		{
#pragma HLS unroll
			h_in[k] = dbuf[k] + (adiff_h_t)zbuf[k];
		}
		bool trk_pv[PE_NUM];
		adiff_h_t trk_hv[PE_NUM];
		adiff_t u_in[PE_NUM], y_in[PE_NUM];
		bool fd_in[PE_NUM];
		tbp_t tbp_out[PE_NUM];
		bool ni_out[PE_NUM], nd_out[PE_NUM];
#pragma HLS array_partition variable = trk_pv type = complete
#pragma HLS array_partition variable = trk_hv type = complete
#pragma HLS array_partition variable = u_in type = complete
#pragma HLS array_partition variable = y_in type = complete
#pragma HLS array_partition variable = fd_in type = complete
#pragma HLS array_partition variable = tbp_out type = complete
#pragma HLS array_partition variable = ni_out type = complete
#pragma HLS array_partition variable = nd_out type = complete
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			u_in[k] = u_buff[k];
			y_in[k] = y_buff[k];
			fd_in[k] = fd_buff[k];
		}
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			const bool rp = rp_sr[k], kp = kp_sr[k];
			const bool pred = rp && cp_reg[k];
			adiff_t v_new, x_new, u_new, y_new;
			bool fi_new, fd_new;
			tbp_t t_ptr;
			adiff_s_t z;
#ifdef CLK_CELLF
			ADiffPESf(sp_reg[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
					  k_op, k_oe, k_q, v_new, x_new, fi_new, u_new, y_new, fd_new, t_ptr, z);
#if !defined(__SYNTHESIS__) && !defined(ADIFF_NO_CSIM_ASSERT) && !defined(CLK_CELLF_MUT)
			if (pred)
			{
				adiff_t v2, x2, u2, y2;
				bool fi2, fd2;
				tbp_t t2;
				adiff_s_t z2;
				ADiffPES(sp_reg[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
						 k_op, k_oe, k_q, v2, x2, fi2, u2, y2, fd2, t2, z2);
				if (v2 != v_new || x2 != x_new || u2 != u_new || y2 != y_new || fi2 != fi_new || fd2 != fd_new ||
					t2 != t_ptr || z2 != z)
				{
					std::fprintf(stderr, "CLK_CELLF_MISMATCH k=%d\n", k);
					std::abort();
				}
			}
#endif
#else
			ADiffPES(sp_reg[k], v_reg[k], x_reg[k], fi_reg[k], u_in[k], y_in[k], fd_in[k],
					 k_op, k_oe, k_q, v_new, x_new, fi_new, u_new, y_new, fd_new, t_ptr, z);
#endif
#if !defined(__SYNTHESIS__) && !defined(ADIFF_NO_CSIM_ASSERT)
			{
				const adiff_h_t h_abs = d0_reg[k] + (adiff_h_t)z;
				if (pred && ((int)h_abs != (int)d0_reg[k] + (int)z || (int)h_abs < 0 ||
							 (int)v_new != (int)z - (int)u_in[k] || (int)u_new != (int)z - (int)v_reg[k] ||
							 (fi_new && (int)x_new != (int)k_op - ((int)z - ((int)v_reg[k] + (int)x_reg[k]))) ||
							 (fd_new && (int)y_new != (int)k_op - ((int)z - ((int)u_in[k] + (int)y_in[k])))))
				{
					std::fprintf(stderr, "ADIFF_LOCAL_RANGE_OVERFLOW d0=%d z=%d u=%d v=%d\n", (int)d0_reg[k], (int)z, (int)u_in[k], (int)v_reg[k]);
					std::abort();
				}
			}
#endif
			// tracker: PE k's cell of the previous iteration (H formed by the PE below)
			trk_pv[k] = pred_d[k];
			trk_hv[k] = h_in[k + 1];
			pred_d[k] = pred;
			zbuf[k + 1] = z;
			dbuf[k + 1] = d0_reg[k];
			// s' of the next cell: max(-D0', s_next); D0' = h_in if the next cell continues the strip, else 0 (column 0)
			adiff_s_t sp_new;
#if LCLK_SPT
#ifndef __SYNTHESIS__
			if (spd[k] && pred)
			{
				std::fprintf(stderr, "LCLK_SPT: s' differs from the base form on a valid cell k=%d t=%d\n", k, (int)t);
				std::abort();
			}
#endif
			if (k == 0)
#endif
			{
				const adiff_s_t s_next = (lq_reg[k] == lr[k]) ? s_match : s_mismatch;
				const adiff_h_t h = h_in[k];
				const bool hneg = h[ADIFF_HB - 1];
				const bool hsmall = (h.range(ADIFF_HB - 1, FAST_ADIFF_W) == 0);
				const ap_int<FAST_ADIFF_W + 3> hl = (ap_int<FAST_ADIFF_W + 3>)(ap_uint<FAST_ADIFF_W>)h.range(FAST_ADIFF_W - 1, 0);
				const ap_int<FAST_ADIFF_W + 3> nsn = (lq_reg[k] == lr[k]) ? ns_match : ns_mismatch;
				const bool take = kp ? (hneg || (hsmall && hl < nsn)) : ((ap_int<FAST_ADIFF_W + 3>)0 < nsn);
				adiff_s_t nh;
				nh.range(FAST_ADIFF_W, 0) = (ap_uint<FAST_ADIFF_W + 1>)(0 - (ap_uint<FAST_ADIFF_W + 1>)h.range(FAST_ADIFF_W, 0));
				if (!kp) nh = 0;
				sp_new = take ? nh : s_next;
			}
#if LCLK_SPT
			else
			{
				// h >= 0 on every cell whose s' is used (valid next cell; local H): then (hneg || (hsmall && hl < nsn))
				// == (h < nsn) since nsn = -s_next <= 32. A negative h only occurs on cells nobody reads (csim checks).
				const adiff_h_t h = h_in[k];
				const ap_int<FAST_ADIFF_W + 3> nsn = nsnx[k];
				const bool take = kp ? ((ap_int<ADIFF_HB + 1>)h < (ap_int<ADIFF_HB + 1>)nsn) : ((ap_int<FAST_ADIFF_W + 3>)0 < nsn);
				adiff_s_t nh;
				nh.range(FAST_ADIFF_W, 0) = (ap_uint<FAST_ADIFF_W + 1>)(0 - (ap_uint<FAST_ADIFF_W + 1>)h.range(FAST_ADIFF_W, 0));
				if (!kp) nh = 0;
				sp_new = take ? nh : snx[k];
#ifndef __SYNTHESIS__
				{
					const adiff_s_t s_next = (lq_reg[k] == lr[k]) ? s_match : s_mismatch;
					const ap_int<FAST_ADIFF_W + 3> nsn0 = (lq_reg[k] == lr[k]) ? ns_match : ns_mismatch;
#ifndef LCLK_SPT_MUT
					if (s_next != snx[k] || nsn0 != nsn)
					{
						std::fprintf(stderr, "LCLK_SPT: lookahead s_next mismatch k=%d t=%d\n", k, (int)t);
						std::abort();
					}
#endif
					const bool hneg = h[ADIFF_HB - 1];
					const bool hsmall = (h.range(ADIFF_HB - 1, FAST_ADIFF_W) == 0);
					const ap_int<FAST_ADIFF_W + 3> hl = (ap_int<FAST_ADIFF_W + 3>)(ap_uint<FAST_ADIFF_W>)h.range(FAST_ADIFF_W - 1, 0);
					const bool take0 = kp ? (hneg || (hsmall && hl < nsn0)) : ((ap_int<FAST_ADIFF_W + 3>)0 < nsn0);
					const adiff_s_t sp0 = take0 ? nh : s_next;
					spd[k] = (sp0 != sp_new);
#ifndef LCLK_SPT_MUT
					if (spd[k] && !(kp && hneg))
					{
						std::fprintf(stderr, "LCLK_SPT: s' differs with h >= 0 k=%d t=%d\n", k, (int)t);
						std::abort();
					}
#else
					spd[k] = false;
#endif
				}
#endif
			}
#endif
			// v2: D0 / v / x / fI take the next cell's value every iteration: kp (next column continues the strip) ->
			// this cell's outputs, else the column-0 values. kp implies rp; when rp is false the next valid cell of this
			// PE (if any) is a column 0, so no hold (no clock enable, no extra select on the x / v recurrences).
			d0_reg[k] = kp ? h_in[k] : (adiff_h_t)0;
			sp_reg[k] = sp_new;
			tbp_out[k] = t_ptr;
			ni_out[k] = fi_new;
			nd_out[k] = fd_new;
#ifdef SWG_MS_MUT_RST
			v_reg[k] = rp ? v_new : v_reg[k];  // mutation test only: v not restarted at the strip switch
#else
			v_reg[k] = kp ? v_new : (adiff_t)0;
#endif
			x_reg[k] = kp ? x_new : (adiff_t)k_oe;
			fi_reg[k] = kp && fi_new;
			u_buff[k + 1] = u_new;
			y_buff[k + 1] = y_new;
			fd_buff[k + 1] = fd_new;
		}
		// next strip's query chars (PE k, nx[k]) and row mask (nx[k + 1]); qd is stable while the pulse runs
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			if (nx_sr[k])
				lq_reg[k] = qd.range(2 * k + 1, 2 * k);
			if (nx_sr[k + 1])
				cp_reg[k] = !qd_last || lmask[k];
		}
#if LCLK_SPT
		for (int k = 1; k < PE_NUM; k++)
		{
#pragma HLS unroll
#ifdef LCLK_SPT_MUT
			const bool eq = (lq_reg[k] == lr[k]);  // mutation test only: the reference char of the wrong PE
#else
			const bool eq = (lq_reg[k] == lr[k - 1]);
#endif
			snx[k] = eq ? s_match : s_mismatch;
			nsnx[k] = eq ? ns_match : ns_mismatch;
		}
#endif
		{
			const bool red_it = (t >= t_red0);
			const ap_uint<AdiffClog2(PE_NUM)> ridx = (ap_uint<AdiffClog2(PE_NUM)>)(t - t_red0);
			adiff_h_t rh;
			ms_t_t rpt;
#if LCLK_TRST
			ADiffTrkStepM<B>(trst, trk_pv, trk_hv, (ms_t_t)(t - 1), ridx, rh, rpt);
#ifndef LCLK_TRST_MUT
			trst = false;  // (LCLK_TRST_MUT: never cleared, the tracker resets every iteration: mutation test only)
#endif
#else
			ADiffTrkStepM<B>(t == 0, trk_pv, trk_hv, (ms_t_t)(t - 1), ridx, rh, rpt);
#endif
#if LCLK_RED
			if (rd_v && (rd_i == 0 || rd_h > red_h))
			{
				red_h = rd_h;
				red_mp = (idx_t)rd_i;
				red_pt = rd_p;
			}
			rd_v = red_it;
			rd_i = ridx;
			rd_h = rh;
			rd_p = rpt;
#else
			if (red_it && (ridx == 0 || rh > red_h))
			{
				red_h = rh;
				red_mp = (idx_t)ridx;
				red_pt = rpt;
			}
#endif
		}
		// PE PE-1's row for the next strip (unconditional: a column is rewritten only after the next strip read it)
		ird[jo] = ADiffPackRow(u_buff[PE_NUM], y_buff[PE_NUM], fd_buff[PE_NUM]);
		jo = (jo + 1 == P) ? (ms_p_t)0 : (ms_p_t)(jo + 1);
		if (t < n_st)
		{
			ach_w_t cw;
			cw.addr = wa;
			cw.ck = wck;
			cw.last = false;
			cw.w = TBMem::PackReloc(tbp_out, ni_out, nd_out);
			wq.write(cw);
		}
		// next word's address: + 1, or strip s0's first body word in its own slot (base from the grant token)
#ifdef SWG_MS_MUT_RELOC
		// mutation test only: head words of strip s0 >= 1 at their old place (slot(s0) + w), not relocated
		if (sw)
		{
			bb = par ? (ap_uint<16>)(bb - ACH_WPS) : (ap_uint<16>)(bb + ACH_WPS);
			wa = bb;
			wck = wck + 1;
		}
		else
			wa = wa + 1;
		(void)g_tok;
#else
		if (gr_it)
		{
			const ap_uint<16> stp = g_tok ? (ap_uint<16>)ACH_WPS : (ap_uint<16>)0;
			bb = par ? (ap_uint<16>)(bb - stp) : (ap_uint<16>)(bb + stp);
			wa = bb + (ap_uint<16>)(PE_NUM - 1);
#ifndef SWG_MS_MUT_CK
			wck = wck + 1;
#endif
		}
		else
			wa = wa + 1;
#ifdef SWG_MS_MUT_CK
		// mutation test only: the tag follows the slot one strip late (body words of strip s0 gated on grant s0 - 1)
		if (sw)
			wck = s0;
#endif
#endif
#if LCLK_CTL
#ifndef __SYNTHESIS__
		if (qld != (w0 == (ap_uint<13>)PE_NUM && more) || (qld && (qa != ((s0 + 1) & (CK_NUM - 1)) || qdl != (s0 + 2 == n_ck))))
		{
#ifndef LCLK_CTL_MUT
			std::fprintf(stderr, "LCLK_CTL: registered query load mismatch t=%d\n", (int)t);
			std::abort();
#endif
		}
#endif
		if (qld)
		{
			qd = query[qa];
			qd_last = qdl;
		}
		qld = (w0 == (ap_uint<13>)(PE_NUM - 1)) && more;
		qdl = (s0 + 2 == n_ck);
#ifndef LCLK_CTL_MUT
		// (LCLK_CTL_MUT: address not advanced at a strip switch: mutation test only. A first form, the load one
		// iteration early, is benign: the last qd use, the row-mask pulse at PE PE - 1, is at w0 = PE - 2.)
		if (sw)
			qa = (ap_uint<7>)((s0 + 2) & (CK_NUM - 1));
#endif
#else
		if (w0 == (ap_uint<13>)PE_NUM && more)
		{
			qd = query[(s0 + 1) & (CK_NUM - 1)];
			qd_last = (s0 + 2 == n_ck);
		}
#endif
		if (sw)
			s0++;
		w0 = w0n;
	}
#if LCLK_RED
#ifndef LCLK_RED_MUT
	if (rd_v && (rd_i == 0 || rd_h > red_h))  // the last iteration's tracker read
	{
		red_h = rd_h;
		red_mp = (idx_t)rd_i;
		red_pt = rd_p;
	}
#endif
#endif
	red.h = red_h;
	red.mp = red_mp;
	red.pt = red_pt;
	p_out = P;
}
#endif // SWG_MERGED_STRIPS

// [dphls_swg_chase] AlignStatic's fill half (same calls, same order) for the chasing store (notes/swg_chase/NOTES.md).
// Strip ic of this batch goes to slot par ? CKM - ic : ic (physical base slot * WPS); the logical layout (p_col of the
// max, the traceback's columns) is unchanged. Synthesis: before strip ic the fill reads the owner's grant ic; the token
// (always 1) feeds the strip index ic_g passed to ChunkComputeADiff (its slot address and the tracker reset), so the
// call cannot start before the read (notes/chase3: without a data dependence HLS read the grant after the call).
// csim: no grant read (the fill runs before the owner); the owner applies a write of strip j only once j is granted.
template <int B>
void Align::Rectangular::AlignFillChase(const qry_store_t &query, const ref_store_t &reference, const idx_t query_length,
										const idx_t reference_length, const Penalties &penalties, const bool do_fill,
										const bool par, ach_wq_t &wq, hls::stream<ap_uint<1>> &gq, int &tb_ck, int &tb_pe,
										int &tb_col, idx_t &tb_i, idx_t &tb_j ACH_PP_PARAM)
{
#pragma HLS inline off
	ap_uint<6> n_gr = 0;
	if (do_fill)
	{
#ifdef SWG_MERGED_STRIPS
		const int adiff_op = penalties.open.to_int(), adiff_ext = penalties.extend.to_int();
		const adiff_s_t adiff_s_match = ADiffS(penalties.match.to_int(), adiff_op, adiff_ext);
		const adiff_s_t adiff_s_mismatch = ADiffS(penalties.mismatch.to_int(), adiff_op, adiff_ext);
		const adiff_s_t adiff_k_op = (adiff_s_t)adiff_ext;
		const adiff_w_t adiff_k_q = (adiff_w_t)(-adiff_op);
		const adiff_s_t adiff_s_lo = adiff_s_match < adiff_s_mismatch ? adiff_s_match : adiff_s_mismatch;
		const adiff_s_t adiff_k_oe = (adiff_s_t)(adiff_op + adiff_ext);
		ADiffRedM red_m;
		red_m.h = ADIFF_TRK_INIT;
		red_m.mp = 0;
		red_m.pt = 0;
		ms_p_t pp = PE_NUM + SWG_MS_RDM;
		// an empty query has no strip (the per-strip loop ran no iteration; the drain below reads every grant)
		if (query_length > 0)
			Align::Rectangular::ChunkComputeMergedA<B>(query, reference, query_length, reference_length, par, adiff_s_match,
				adiff_s_mismatch, adiff_k_op, adiff_k_oe, adiff_k_q, adiff_s_lo, wq, gq, n_gr, red_m, pp);
		// strip and in-strip wavefront of the max cell: t - PE = strip * P + column (column < P), restoring division
		const bool none = (red_m.h == ADIFF_TRK_INIT);  // no valid cell: stock p_col 0, ck 0, PE 0
		ms_t_t xr = red_m.pt - (ms_t_t)red_m.mp;
		ap_uint<7> sm = 0;
		for (int b = MS_CKLG - 1; b >= 0; b--)
		{
#pragma HLS unroll
			const ms_t_t d = (ms_t_t)pp << b;
			if (xr >= d)
			{
				xr -= d;
				sm[b] = 1;
			}
		}
		const idx_t m_ck = none ? (idx_t)0 : (idx_t)sm;
		const idx_t m_pcol = m_ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) + (none ? (idx_t)0 : (idx_t)(xr + (ms_t_t)red_m.mp));
		const idx_t max_pe = red_m.mp;
		tb_i = m_ck * PE_NUM + max_pe;
		tb_j = m_pcol - m_ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) - max_pe;
		tb_ck = m_ck;
		tb_pe = max_pe;
		tb_col = m_pcol;
		tb_pp = (int)pp;
#else
		adiff_row_t init_row_score[MAX_REFERENCE_LENGTH];  // {flag, y, u} of the previous strip's last row
#pragma HLS bind_storage variable = init_row_score type = ram_t2p impl = bram
		const int adiff_op = penalties.open.to_int(), adiff_ext = penalties.extend.to_int();
		const adiff_s_t adiff_s_match = ADiffS(penalties.match.to_int(), adiff_op, adiff_ext);
		const adiff_s_t adiff_s_mismatch = ADiffS(penalties.mismatch.to_int(), adiff_op, adiff_ext);
		const adiff_s_t adiff_k_op = (adiff_s_t)adiff_ext;
		const adiff_w_t adiff_k_q = (adiff_w_t)(-adiff_op);
		const adiff_s_t adiff_s_lo = adiff_s_match < adiff_s_mismatch ? adiff_s_match : adiff_s_mismatch;
		const adiff_s_t adiff_k_oe = (adiff_s_t)(adiff_op + adiff_ext);
		const adiff_t adiff_k_ext = (adiff_t)adiff_ext;
		ADiffRed adiff_red;
		adiff_red.h = ADIFF_TRK_INIT;
		adiff_red.mp = 0;
		adiff_red.pc = 0;
		adiff_red.ck = 0;
		bool col_pred[PE_NUM];
#pragma HLS array_partition variable = col_pred type = complete
		char_t local_query[PE_NUM];
		idx_t p_cols;
	Iterating_Chunks:
		for (idx_t i = 0, ic = 0; i < query_length; i += PE_NUM, ic++)
		{
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = CK_NUM max = CK_NUM
#endif
#ifdef __SYNTHESIS__
			const ap_uint<1> g_tok = gq.read();
			const idx_t ic_g = ic + (idx_t)g_tok - 1;
			n_gr++;
#else
			const idx_t ic_g = ic;
#endif
			idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);
#ifdef CLK_COLPRED
			// [dphls_swg_clk] CLK_COLPRED: col_pred[k] = k < min(PE, rem) (rem = query_length - i > 0) equals
			// big || k < rem.low with big = (rem >= PE): for rem < PE, rem == its low log2(PE) bits. The 128 compares
			// no longer hang off the min-select carry (chip: one CARRY8 output with fanout 3,956 per block; OOC
			// swg_base class "fill strip ctl" sub_ln1654 -> icmp_ln172_*, -0.673 @2.6 ns); each is a narrow constant
			// compare of rem's low bits, OR'd with one shared flag.
			{
				const idx_t rem = query_length - i;
				const bool big = rem >= (idx_t)PE_NUM;
				const ap_uint<AdiffClog2(PE_NUM)> rlo = (ap_uint<AdiffClog2(PE_NUM)>)rem;
				const qry_word_t w = query[i / PE_NUM];
				for (int k = 0; k < PE_NUM; k++)
				{
#pragma HLS unroll
					local_query[k] = w.range(2 * k + 1, 2 * k);
#ifdef CLK_COLPRED_MUT
					col_pred[k] = big || ((ap_uint<AdiffClog2(PE_NUM) + 1>)k <= (ap_uint<AdiffClog2(PE_NUM) + 1>)rlo);  // mutation: off by one
#else
					col_pred[k] = big || ((ap_uint<AdiffClog2(PE_NUM) + 1>)k < (ap_uint<AdiffClog2(PE_NUM) + 1>)rlo);
#endif
				}
#ifndef __SYNTHESIS__
				for (int k = 0; k < PE_NUM; k++)
					if (col_pred[k] != ((idx_t)k < local_query_length) && !CLK_COLPRED_MUT_ON)
					{
						std::fprintf(stderr, "CLK_COLPRED mismatch k=%d rem=%d\n", k, (int)rem);
						std::abort();
					}
#endif
			}
#else
			Align::PrepareLocalsChunk<PE_NUM>(query, local_query, col_pred, local_query_length, i);
#endif
#ifdef ACHASE_MUT_FMAP
			p_cols = ic_g * ACH_WPS;  // mutation test only: the fill ignores the slot map
#else
			p_cols = (par ? (idx_t)(ACH_CKM - ic_g) : ic_g) * ACH_WPS;
#endif
			Align::Rectangular::ChunkComputeADiff<B>(local_query, reference, init_row_score, p_cols, ic_g,
				local_query_length, reference_length, col_pred, adiff_s_match, adiff_s_mismatch, adiff_k_op, adiff_k_oe,
				adiff_k_q, adiff_k_ext, adiff_s_lo, (bool)(query_length - i <= (idx_t)PE_NUM), adiff_red, wq);
		}
		const bool none = (adiff_red.h == ADIFF_TRK_INIT);  // no valid cell: stock p_col 0, ck 0, PE 0
		const idx_t m_ck = none ? (idx_t)0 : (idx_t)adiff_red.ck;
		const idx_t m_pcol = m_ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) + (none ? (idx_t)0 : (idx_t)adiff_red.pc);
		const idx_t max_pe = adiff_red.mp;
		tb_i = m_ck * PE_NUM + max_pe;
		tb_j = m_pcol - m_ck * (MAX_REFERENCE_LENGTH + PE_NUM - 1) - max_pe;
		tb_ck = m_ck;
		tb_pe = max_pe;
		tb_col = m_pcol;
#endif // SWG_MERGED_STRIPS
	}
#ifdef __SYNTHESIS__
	// the unused grants (short query / no fill): the traceback has then left every slot
ChaseGrantDrain:
	for (; n_gr < CK_NUM; n_gr++)
		gq.read();
#endif
	ach_w_t m;
	m.addr = 0;
	m.ck = 0;
	m.last = true;
	m.w = 0;
	wq.write(m);
}
#define ACHASE_FILL_INST(b) template void Align::Rectangular::AlignFillChase<b>(const qry_store_t &, \
	const ref_store_t &, const idx_t, const idx_t, const Penalties &, const bool, const bool, ach_wq_t &, \
	hls::stream<ap_uint<1>> &, int &, int &, int &, idx_t &, idx_t & ACH_PP_ARG(int &));
ACHASE_FILL_INST(0)
#if N_BLOCKS > 1
ACHASE_FILL_INST(1)
#endif
#if N_BLOCKS > 2
ACHASE_FILL_INST(2)
#endif
#if N_BLOCKS > 3
ACHASE_FILL_INST(3)
#endif
#if N_BLOCKS > 4
#error "FAST_ACHASE: add instantiations for N_BLOCKS > 4"
#endif
#endif // FAST_ACHASE

void SwapBuffer(score_vec_t *&a, score_vec_t *&b)
{
	score_vec_t *temp = a;
	a = b;
	b = temp;
}

void Align::UpdateDPMem(dp_mem_block_t &dp_mem, idx_t i, chunk_col_scores_inf_t &init_col_scr, score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH])
{
	Align::UpdateDPMemShift(dp_mem);
	Align::UpdateDPMemSet(dp_mem, i, init_col_scr, init_row_scr);
}

void Align::UpdateDPMemShift(dp_mem_block_t &dp_mem)
{
#pragma HLS array_partition variable = dp_mem type = complete dim = 0
	for (int i = 0; i < PE_NUM + 1; i++)
	{
#pragma HLS unroll
		dp_mem[i][2] = dp_mem[i][1];
		dp_mem[i][1] = dp_mem[i][0];
	}
}

void Align::UpdateDPMemSet(dp_mem_block_t &dp_mem, idx_t i, chunk_col_scores_inf_t &init_col_scr, score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH])
{
#pragma HLS array_partition variable = dp_mem type = complete dim = 0

	if (i < MAX_REFERENCE_LENGTH)
	{ // FIXME: Actually this could also be actual_reference_length
		dp_mem[0][1] = init_row_scr[i];
	}

	// Set the computation for the 0th column
	if (i < PE_NUM)
	{
		dp_mem[i][2] = init_col_scr[i];			// set initial diagonal score
		dp_mem[i + 1][1] = init_col_scr[i + 1]; // set initial left score
	}

	// FIXME: Set i = 0 case in Chunk compute loop, doesn't requires an update
}

void Align::Fixed::AlignStatic(
	const char_t (&query)[MAX_QUERY_LENGTH],
	const char_t (&reference)[MAX_REFERENCE_LENGTH],
	const idx_t query_length,
	const idx_t reference_length,
	const Penalties &penalties,
#ifdef LOCAL_TRANSITION_MATRIX
	const type_t (&transitions)[TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
	idx_t &tb_i, idx_t &tb_j
#ifndef NO_TRACEBACK
	, tbr_t (&tb_out)[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH]
#endif
#ifdef SCORED
	, type_t &score
#endif
#ifdef CMAKEDEBUG
	, Container &debugger
#endif
){

// This is to make this function compilable if in rectangular banding and BANDWIDTH not defined. 
#ifndef  BANDWIDTH
#define  BANDWIDTH 0
#endif

	// >>> Initialization >>>
	score_vec_t init_col_score[MAX_QUERY_LENGTH];
	score_vec_t init_row_score[MAX_REFERENCE_LENGTH];

#ifndef NO_TRACEBACK
	tb_mem_t tbp_matrix;
#endif

#ifdef LOCAL_TRANSITION_MATRIX
	type_t local_transitions[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE];
#pragma HLS array_partition variable = local_transitions type = complete dim = 1
#pragma HLS bind_storage variable = local_transitions type = ram_1p impl = bram
	// fill out the local transition matrix
	for (idx_t i = 0; i < TRANSITION_MATRIX_SIZE; i++)
	{
		for (idx_t j = 0; j < TRANSITION_MATRIX_SIZE; j++)
		{
			for (idx_t k = 0; k < PE_NUM; k++)
			{
#pragma HLS unroll
				local_transitions[k][i][j] = transitions[i][j];
			}
		}
	}
#endif


#ifdef CMAKEDEBUG
#ifndef NO_TRACEBACK
	// initialize tbp_matrix with TB_PH
	for (int i = 0; i < PE_NUM; i++)
	{
		for (int j = 0; j < TBMEM_SIZE; j++)
		{
#if TB_SCHEME == 0
			tbp_matrix[i][j] = tbp_t(0);
#endif
		}
	}
#endif
#endif

#ifndef NO_TRACEBACK
#if TB_SCHEME == 0
#pragma HLS array_partition variable = tbp_matrix type = cyclic factor = PRAGMA_PE_NUM dim = 1
#elif defined(TB_PORT_BITS)
	// E6: one physical write port; forbid HLS from auto-partitioning the memory into more ports.
#pragma HLS array_partition variable = tbp_matrix off = true
#endif
#if TB_IMPL == 1
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = bram
#elif TB_IMPL == 2 && defined(TB_II) && TB_II == 2
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = uram latency = 2
#elif TB_IMPL == 2
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = uram
#elif TB_IMPL == 3
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = lutram
#endif
#endif

#ifdef CMAKEDEBUG
	// print l_lims and u_lims
	// std::cout << "Lower limits: ";
	// for (int j = 0; j < MAX_QUERY_LENGTH; j++) {
	// 	std::cout << l_lims[j] << " ";
	// }
	// std::cout << endl << "Upper limits: ";
	// for (int j = 0; j < MAX_QUERY_LENGTH; j++) {
	// 	std::cout << u_lims[j] << " ";
	// }
	// std::cout << endl;
#endif

	// Declare and initialize maximum scores.
	ScorePack maximum;
	ScorePack local_max[PE_NUM];
	
#pragma HLS aggregate variable=local_max

	ALIGN_TYPE::InitializeScores(init_col_score, init_row_score, penalties);
	ALIGN_TYPE::InitializeMaxScores(local_max, query_length, reference_length);

	char_t local_query[PE_NUM];
	chunk_col_scores_inf_t local_init_col_score;
	local_init_col_score[PE_NUM] = score_vec_t(0); // Always initialize the upper left cornor to 0

	bool col_pred[PE_NUM];
	idx_t l_lim_reg = -BANDWIDTH;
	idx_t u_lim_reg = BANDWIDTH - 1;  // we don't need to - 1 because the cell score is 0 only when it's out of the band

#pragma HLS array_partition variable = local_query type = complete
#pragma HLS array_partition variable = col_pred type = complete

	idx_t p_col_offset = 0;
	idx_t p_col = 0;
	idx_t p_cols_internal_offset = BANDWIDTH;

Iterating_Chunks:
	for (idx_t i = 0, ic = 0; i < query_length; i += PE_NUM, ic++)
	{
		idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);

		p_col = p_cols_internal_offset + p_col_offset;
		p_cols_internal_offset = p_cols_internal_offset > PE_NUM ? (idx_t) ( p_cols_internal_offset -  PE_NUM) : (idx_t) 0;

		Align::Fixed::PrepareLocals<PE_NUM, MAX_QUERY_LENGTH>(
			query,
			init_col_score,
			local_query,
			local_init_col_score,
			col_pred,
			local_query_length,
			i
		); // Prepare the local query and the local column scores
		
		Align::Fixed::ChunkCompute(
			i,
			local_query,
			reference,
			local_init_col_score,
			init_row_score,
			p_col, ic,
			l_lim_reg, u_lim_reg, 
			col_pred,
			query_length, local_query_length, reference_length,
			penalties,
#ifdef LOCAL_TRANSITION_MATRIX
			local_transitions,
#endif
			local_max
#ifndef NO_TRACEBACK
			, tbp_matrix
#endif
#ifdef CMAKEDEBUG
			, debugger
#endif
		);

		// Set the physical column offsets for the next chunk
		p_col_offset += TB_CHUNK_WIDTH;
	}

    idx_t max_pe = 0;
    Align::FindMax::ReductionMaxScores(local_max, maximum, max_pe);

    // >>> Traceback >>>
    tb_i = maximum.ck * PE_NUM + max_pe;
    tb_j = maximum.p_col - (maximum.ck) * TB_CHUNK_WIDTH - max_pe  + (PE_NUM * maximum.ck - BANDWIDTH);

#ifdef CMAKEDEBUG
    // print tracevack start idx
    std::cout << "Traceback start idx: " << maximum.ck << " "<< tb_i << " " << tb_j << endl;
    std::cout << "Traceback start idx physical: " << max_pe << " " << maximum.p_col << endl;
#endif

#ifdef SCORED
	score = maximum.score;
#endif
#ifndef NO_TRACEBACK
#ifdef FAST_TBOUT
    idx_t tb_len_unused;
    Traceback::TracebackFixedSize<2 * BANDWIDTH - 1>(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j, tb_len_unused);
#else
    Traceback::TracebackFixedSize<2 * BANDWIDTH - 1>(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j);
#endif
#endif
#ifdef CMAKEDEBUG
	std::cout << "Traceback done" << std::endl;
#endif
}

void Align::Fixed::ChunkCompute(
	const idx_t chunk_row_offset,
	const input_char_block_t &local_query,
	const char_t (&reference)[MAX_REFERENCE_LENGTH],
	const chunk_col_scores_inf_t &init_col_scr,
	score_vec_t (&init_row_scr)[MAX_REFERENCE_LENGTH],
	idx_t p_cols, const idx_t ck_idx,
	idx_t &l_lim_reg, idx_t &u_lim_reg,
	const bool (&col_pred)[PE_NUM],
	const idx_t global_query_length, const idx_t local_query_length, const idx_t reference_length,
	const Penalties &penalties,
#ifdef LOCAL_TRANSITION_MATRIX
	const type_t (&transitions)[PE_NUM][TRANSITION_MATRIX_SIZE][TRANSITION_MATRIX_SIZE],
#endif
	ScorePack (&max)[PE_NUM] // write out so must pass by reference
#ifndef NO_TRACEBACK
	, tb_mem_t &chunk_tbp_out
#endif
#ifdef CMAKEDEBUG
	, Container &debugger
#endif
		){

#ifdef CMAKEDEBUG
	// std::cout << "Started Chunk: " << ck_idx << std::endl;
	// // print local l lim and local u lim
	// std::cout << "Local Lower limits: ";
	// for (int j = 0; j < PE_NUM; j++) {
	// 	std::cout << local_l_lim[j] << " ";
	// }
	// std::cout << endl << "Local Upper limits: ";
	// for (int j = 0; j < PE_NUM; j++) {
	// 	std::cout << local_u_lim[j] << " ";
	// }
	// std::cout << endl;
#endif

	bool predicate[PE_NUM];
	Utils::Init::ArrSet<bool, PE_NUM>(predicate, false);

	char_t local_reference[PE_NUM]; // local reference
	tbp_vec_t tbp_out;
	dp_mem_block_t dp_mem;
	score_vec_t score_buff[PE_NUM + 1];
	
#pragma HLS array_partition variable = predicate type = complete
#pragma HLS array_partition variable = local_query type = complete
#pragma HLS array_partition variable = local_reference type = complete
#pragma HLS array_partition variable = dp_mem type = complete
#pragma HLS array_partition variable = tbp_out type = complete
#pragma HLS array_partition variable = score_buff type = complete

	const idx_t chunk_start_col = l_lim_reg > 0 ? l_lim_reg : (idx_t) 0;
	const idx_t chunk_end_col = u_lim_reg + PE_NUM - 1 <= reference_length - 1 ? (idx_t) (u_lim_reg + PE_NUM - 1): (idx_t) (reference_length - 1);  
	idx_t entering_pe = 0;
	idx_t exiting_pe = 0;
	bool entering = false;
	bool exiting = false;
	bool entering_shift[PE_NUM];
	bool exiting_shift[PE_NUM];
#pragma HLS array_partition variable = entering_shift type = complete
#pragma HLS array_partition variable = exiting_shift type = complete
	Utils::Init::ArrSet<bool, PE_NUM>(entering_shift, false);
	Utils::Init::ArrSet<bool, PE_NUM>(exiting_shift, true);

	// Set the upper left corner cell of the chunk, depending whether it's the first chunk. 
	dp_mem[0][0] = l_lim_reg > 0 ? init_row_scr[chunk_start_col-1] : init_col_scr[0];

Iterating_Wavefronts:
	for (idx_t i = chunk_start_col; i < chunk_end_col + local_query_length; i++)
	{
#pragma HLS pipeline II = 1

// It's weird that if we don't remove this line after remove the tbp_matrix in no traceback mode, the synthesis will run into 
// an infinite loop in implementing the init_row_scr. 
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false

#ifdef CMAKEDEBUG
	// Translate init_row_scr buffer like we did for the reference
	// by putting it into a vector of float type
	std::vector<float> init_row_scr_f;
	for (int j = 0; j < MAX_REFERENCE_LENGTH; j++)
	{
		init_row_scr_f.push_back((float) init_row_scr[j][0]);
	}
#endif
		
		entering = (entering_pe < PE_NUM && (l_lim_reg > 0 ? l_lim_reg : (idx_t) 0) == i - entering_pe);
		exiting = (exiting_pe < PE_NUM && (u_lim_reg < reference_length ? u_lim_reg : reference_length) == i - exiting_pe);
		if (entering) Utils::Array::ShiftRight<bool, PE_NUM>(entering_shift, true);

		
		for (int j = 0; j < PE_NUM; j++)
		{
#pragma HLS unroll
			predicate[j] = col_pred[j] && entering_shift[j] && exiting_shift[j];
		}

		Utils::Array::ShiftRight<char_t, PE_NUM>(local_reference, i < MAX_REFERENCE_LENGTH ? reference[i] : ZERO_CHAR);

		Align::PrepareScoreBuffer(score_buff, i, init_col_scr, init_row_scr);
		if (exiting) {
			score_buff[exiting_pe] = score_vec_t(NINF);
		}
		if (entering) score_buff[entering_pe + 1] = l_lim_reg <= 0 ? init_col_scr[entering_pe + 1] : score_vec_t(NINF);

		Align::UpdateDPMemSep(dp_mem, score_buff);


#ifdef CMAKEDEBUG
		debugger.set_wf_dp_mem<idx_t>(ck_idx, i, dp_mem);
		debugger.set_score_info_dependency<idx_t>(chunk_row_offset, i, dp_mem);
		debugger.set_score_info_predicates<idx_t>(chunk_row_offset, i, predicate);
		debugger.set_score_info_entering_exiting<idx_t>(chunk_row_offset, i, entering, exiting, entering_pe, exiting_pe);
#endif

		PE::PEUnrollFixedSep(
			dp_mem,
			local_query,
			local_reference,
			penalties,
#ifdef LOCAL_TRANSITION_MATRIX
			transitions,
#endif
			score_buff,
			tbp_out);

#ifndef NO_TRACEBACK
		Align::ArrangeTBP(tbp_out, p_cols, predicate, chunk_tbp_out);
#endif

#ifdef CMAKEDEBUG
		for (int j = 0; j < PE_NUM; j++)
		{
			debugger.set_score(chunk_row_offset, 0, j, i, score_buff[j + 1], predicate[j]);
		}
#endif

		// This should happen before Arrange TBP Arr
		// Because it doesn't increment PE offsets
		// while ArrangeTBPArr does
		Align::PreserveRowScore(
			init_row_scr,
			score_buff[PE_NUM], // score_buff is of the length PE_NUM+1
			predicate[PE_NUM - 1],
			i - PE_NUM + 1);

		ALIGN_TYPE::UpdatePEMaximum(score_buff, max, chunk_row_offset, i, p_cols,
									ck_idx, predicate, global_query_length, reference_length);
		p_cols++;
		if (entering) {
			entering_pe++;
			l_lim_reg++;
		}
		if (exiting) {
			Utils::Array::ShiftRight<bool, PE_NUM>(exiting_shift, false);
			exiting_pe++;
			u_lim_reg++;
		}
	}
}


void Align::Fixed::MapPredicate(
	const idx_t (&local_l_lim)[PE_NUM], const idx_t (&local_u_lim)[PE_NUM],
	const idx_t (&virtual_cols)[PE_NUM], const bool (&col_pred)[PE_NUM],
	bool (&predicate)[PE_NUM]){
		for (int i = 0; i < PE_NUM; i++)
		{
			predicate[i] = col_pred[i] && (virtual_cols[i] >= local_l_lim[i]) && (virtual_cols[i] <= local_u_lim[i]);
		}
	}

#if defined(ADIFF_TSTAT) && !defined(FAST_ACHASE)
// [dphls_swg_lean4] one AlignStatic (and tracker module) per block index
#ifdef SCORED
#define ADIFF_TSTAT_SC , type_t &
#else
#define ADIFF_TSTAT_SC
#endif
#define ADIFF_TSTAT_INST(b) template void Align::Rectangular::AlignStatic<b>(const qry_store_t &, const ref_store_t &, \
	const idx_t, const idx_t, const Penalties &, idx_t &, idx_t &, tb_out_t &, idx_t & ADIFF_TSTAT_SC);
ADIFF_TSTAT_INST(0)
#if N_BLOCKS > 1
ADIFF_TSTAT_INST(1)
#endif
#if N_BLOCKS > 2
ADIFF_TSTAT_INST(2)
#endif
#if N_BLOCKS > 3
ADIFF_TSTAT_INST(3)
#endif
#if N_BLOCKS > 4
#error "ADIFF_TSTAT: add instantiations for N_BLOCKS > 4"
#endif
#endif
