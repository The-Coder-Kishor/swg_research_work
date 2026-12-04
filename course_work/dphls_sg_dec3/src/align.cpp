#ifndef VPP_CLI
#include "../../include/align.h"
#include "../../kernels/dtw/params.h" // FIXME: Temporarily being the DTW Kernel
#else
#include "align.h"
#include "params.h"
#endif

using namespace hls;

#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

#ifdef FAST_TBWIN
#include "tb_win.h"
#ifndef __SYNTHESIS__
TbWin::CsimReader TbWin::g_csim_rd;
#ifdef FAST_CHASE
TbWin::ChaseCsim TbWin::g_csim_own;
#endif
#endif
#endif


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
	, tb_mem_t &chunk_tbp_out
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
#else
	dp_mem[0][0] = init_col_scr[0];
#endif
#ifdef FAST_INIT
	type_t row_acc = 0; // chunk 0: initial row score (i+1)*gap, same additions as Linspace
#endif
#if defined(FAST_INIT) && defined(FAST_INIT_ROWZERO)
	// semi-global (short-long, dphls_semiglobal_fast): row -1 is 0 (free leading reference), as the kernel's
	// InitializeScores; row_acc is then unused.
#define SG_ROW0_VAL ((type_t)0)
#else
#define SG_ROW0_VAL row_acc
#endif

#ifdef FAST_WF2
#if !defined(FAST_INIT) || !defined(FAST_CHUNK) || defined(NO_TRACEBACK) || defined(CMAKEDEBUG) || defined(LOCAL_TRANSITION_MATRIX) || TB_SCHEME == 0
#error "FAST_WF2 supports the FAST_INIT + FAST_CHUNK global-linear bin/r3 configuration only"
#endif
#if defined(FAST_WF4) && !defined(FAST_DIFF)
#error "FAST_WF4 is implemented for the FAST_DIFF + FAST_COLSEL wavefront loop only"
#endif
	// FAST_WF2: two wavefronts per iteration ("two cells per PE per cycle"): the second step uses the first step's
	// scores directly, and both pointer words go to the store as one double word (one write per cycle).
#define WF2_STEP(I, TBP, PCOL)                                                                              \
	{                                                                                                         \
		Align::Rectangular::MapPredicate((I), reference_length, query_length, row_pred, col_pred, predicate); \
		Align::ShiftReference(local_reference, reference, (I), reference_length);                             \
		row_acc += penalties.linear_gap;                                                                      \
		if ((I) < MAX_REFERENCE_LENGTH)                                                                       \
		{                                                                                                     \
			if (ck_idx == 0) score_buff[0][0] = SG_ROW0_VAL;                                                      \
			else score_buff[0] = init_row_scr[(I)];                                                           \
		}                                                                                                     \
		if ((I) < PE_NUM)                                                                                     \
		{                                                                                                     \
			score_vec_t col_v;                                                                                \
			col_v[0] = col_carry[0] + penalties.linear_gap;                                                   \
			col_carry = col_v;                                                                                \
			score_buff[(I) + 1] = col_v;                                                                      \
		}                                                                                                     \
		Align::UpdateDPMemSep(dp_mem, score_buff);                                                            \
		PE::PEUnrollSep(dp_mem, local_query, local_reference, penalties, score_buff, TBP);                    \
		Align::PreserveRowScore(init_row_scr, score_buff[PE_NUM], predicate[PE_NUM - 1], idx_t((I) - PE_NUM + 1)); \
		ALIGN_TYPE::UpdatePEMaximum(score_buff, max, chunk_row_offset, (I), (PCOL), ck_idx, predicate,        \
									global_query_length, reference_length);                                   \
	}
	const idx_t wf_trip = reference_length + query_length - 1;
Iterating_Wavefronts2:
	for (idx_t i = 0; i < wf_trip; i += 2)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = (MAX_REFERENCE_LENGTH + PE_NUM) / 2 max = (MAX_REFERENCE_LENGTH + PE_NUM) / 2
#endif
		tbp_vec_t tbp_a, tbp_b;
#pragma HLS array_partition variable = tbp_a type = complete
#pragma HLS array_partition variable = tbp_b type = complete
		WF2_STEP(i, tbp_a, p_col_offset)
		if (i + 1 < wf_trip)
		{
			WF2_STEP(i + 1, tbp_b, p_col_offset + 1)
		}
		else
		{
			for (int k = 0; k < PE_NUM; k++)
			{
#pragma HLS unroll
				tbp_b[k] = (tbp_t)1;  // padding column (never read): a valid digit for the r3 packer
			}
		}
		TBMem::Write2(chunk_tbp_out, p_col_offset, TBMem::Pack(tbp_a), TBMem::Pack(tbp_b));
		p_col_offset += 2;
	}
#undef WF2_STEP
#elif defined(FAST_COLSEL)
#if !defined(FAST_INIT) || !defined(FAST_CHUNK) || !defined(FAST_IO) || defined(CMAKEDEBUG) || defined(LOCAL_TRANSITION_MATRIX)
#error "FAST_COLSEL supports the FAST_INIT + FAST_CHUNK + FAST_IO global-linear configuration only"
#endif
	// FAST_COLSEL: the same wavefront loop with no index-driven selects on the PE path (they were the start of all
	// 20 worst paths: wavefront index -> ~8 select levels -> PE). Every per-wavefront condition is a register
	// computed one iteration ahead, the column-init injection score_buff[i+1] = col_v becomes a shifting one-hot
	// select, and the reference character comes from a shifting word register instead of a 64:1 select by i % 64.
	ap_uint<PE_NUM> col_sel = 1;              // bit k: this wavefront injects the column score into PE k
	bool col_act = true;                      // i < PE_NUM
	bool in_ref = 0 < reference_length;      // i < reference_length
	bool in_max = true;                       // i < MAX_REFERENCE_LENGTH
	ref_word_t rw_cur = reference[0];         // bits [1:0] = reference char i
Iterating_Wavefronts:
	for (idx_t i = 0; i < reference_length + query_length - 1; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#endif
		Utils::Array::ShiftRight(row_pred, in_ref);  // = MapPredicate
		for (int k = 0; k < PE_NUM; k++)
		{
#pragma HLS unroll
			predicate[k] = row_pred[k] && col_pred[k];
		}
		Utils::Array::ShiftRight<char_t, PE_NUM>(local_reference, in_ref ? (char_t)rw_cur.range(1, 0) : ZERO_CHAR);  // = ShiftReference
		row_acc += penalties.linear_gap;
		if (in_max)
		{
			if (ck_idx == 0) score_buff[0][0] = SG_ROW0_VAL;
			else score_buff[0] = init_row_scr[i];
		}
		if (col_act)
		{
			score_vec_t col_v;
			col_v[0] = col_carry[0] + penalties.linear_gap;
			col_carry = col_v;
			for (int k = 0; k < PE_NUM; k++)
			{
#pragma HLS unroll
				if (col_sel[k]) score_buff[k + 1] = col_v;
			}
		}
		Align::UpdateDPMemSep(dp_mem, score_buff);
		PE::PEUnrollSep(dp_mem, local_query, local_reference, penalties, score_buff, tbp_out);
#ifndef NO_TRACEBACK
		Align::ArrangeTBP(tbp_out, p_col_offset, predicate, chunk_tbp_out);
#endif
		Align::PreserveRowScore(init_row_scr, score_buff[PE_NUM], predicate[PE_NUM - 1], idx_t(i - PE_NUM + 1));
		ALIGN_TYPE::UpdatePEMaximum(score_buff, max, chunk_row_offset, i, p_col_offset, ck_idx, predicate,
									global_query_length, reference_length);
		p_col_offset++;
		// next iteration's conditions and reference word (registers: not on the PE path)
		col_sel <<= 1;
		col_act = (i + 1) < PE_NUM;
		in_ref = (i + 1) < reference_length;
		in_max = (i + 1) < MAX_REFERENCE_LENGTH;
		if (((i + 1) % REF_W) == 0) rw_cur = reference[((i + 1) / REF_W) < REF_WORDS ? (i + 1) / REF_W : 0];
		else rw_cur >>= 2;
	}
#else
Iterating_Wavefronts:
	for (idx_t i = 0; i < reference_length + query_length - 1; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_scr type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#endif

		// std::cout << i << std::endl;

		Align::Rectangular::MapPredicate(i, reference_length, query_length, row_pred, col_pred, predicate);

		Align::ShiftReference(local_reference, reference, i, reference_length);
#if defined(FAST_INIT) || defined(FAST_CHUNK)
		// PrepareScoreBuffer with on-the-fly initial scores (same values, same guards).
#ifdef FAST_INIT
		row_acc += penalties.linear_gap;
#endif
		if (i < MAX_REFERENCE_LENGTH)
		{
#ifdef FAST_INIT
			if (ck_idx == 0) score_buff[0][0] = SG_ROW0_VAL;
			else score_buff[0] = init_row_scr[i];
#else
			score_buff[0] = init_row_scr[i];
#endif
		}
		if (i < PE_NUM)
		{
#ifdef FAST_CHUNK
			score_vec_t col_v;
#ifdef FAST_INIT
			col_v[0] = col_carry[0] + penalties.linear_gap;
#else
			col_v = init_col_glob[chunk_row_offset + i];
#endif
			col_carry = col_v;
			score_buff[i + 1] = col_v;
#else
			score_buff[i + 1] = init_col_scr[i + 1];
#endif
		}
#else
		Align::PrepareScoreBuffer(score_buff, i, init_col_scr, init_row_scr);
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
		Align::ArrangeTBP(tbp_out, p_col_offset, predicate, chunk_tbp_out);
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
#endif // FAST_WF2
}

#ifdef FAST_DIFF
#if !defined(FAST_INIT) || !defined(FAST_CHUNK) || defined(NO_TRACEBACK) || defined(CMAKEDEBUG) || defined(LOCAL_TRANSITION_MATRIX) || defined(FAST_DBUF) || TB_SCHEME == 0 || (defined(FAST_COLSEL) && !defined(FAST_IO))
#error "FAST_DIFF supports the FAST_INIT + FAST_CHUNK global-linear bin/r3 configuration (optionally FAST_WF2, FAST_COLSEL with FAST_IO) only"
#endif
#if !defined(SG_MAX1) || !defined(FAST_INIT_ROWZERO)
#error "dphls_sg_diff: FAST_DIFF is the semi-global (short-long) port and needs SG_MAX1 (and the kernel's FAST_INIT_ROWZERO)"
#endif
// FAST_DIFF: the wavefront loop of ChunkCompute (and of its FAST_WF2 form) with the difference-recurrence PE of
// diff.h. Per PE only a FAST_DIFF_W-bit v register (own left input) and a FAST_DIFF_W-bit u word (to the PE below);
// no diagonal register, no corner/column score carries, no score accumulators:
//   row above the strip: u = 0 (U = gap) for chunk 0, else init_row_diff[i] (u of the previous strip's last row,
//                        written below exactly where PreserveRowScore wrote the score)
//   left column:         v = 0 (V = gap): each v register starts at 0 and only loads once its PE is on a valid cell
//                        (row_pred[k], i.e. 0 <= i-k < reference_length), replacing the score_buff[i+1] injection.
// Inactive cells (before/after the reference, rows past the query) compute don't-care values exactly as before;
// they reach no valid cell: a v register holds 0 until its first valid cell, and a u word reaches the PE below on
// the same column one wavefront later, which is valid iff this one is (rows past the query are never read).
// The traceback pointers are the same values in the same store words; tb_i/tb_j come from InitializeMaxScores'
// INF sentinel at the end cell (UpdatePEMaximum is empty for global linear) and are unchanged.
//
// dphls_sg_diff (semi-global short-long, notes/sg_diff/NOTES.md):
//   row above the strip, chunk 0: H(-1,j) = 0 for all j and H(-1,-1) = 0, so U(-1,j) = 0 and u = -gap (u_row0)
//                        instead of 0. The left column is (i+1)*gap as in global linear (v = 0), corner 0.
//   last-row maximum:    the SG_MAX1 tracker on differences. In the last strip (last_ck) PE r = local_query_length-1
//                        holds row Q-1; trk_sel is its one-hot (constant within the chunk, constant-index select).
//                        trk_acc starts at H(Q-1,-1) = Q*gap (trk_acc0) and adds U = u + gap of PE r on each valid
//                        cell (predicate[r]), in wavefront order (= increasing j), so it is H(Q-1,j) exactly; the
//                        update is the kernel's strict '>' (smallest j wins ties) with that step's p_col.
// Mutation hooks for the gate's mutation test (notes/sg_diff/mut); defaults are the correct code.
#ifndef SG_TRK_CMP
#define SG_TRK_CMP >
#endif
#ifndef SG_TAP_COMP
#define SG_TAP_COMP (PE_NUM - 1)  // SG_TAP delay compensation (mutation: PE_NUM - 2)
#endif
#ifndef SG_PCOL_B
#define SG_PCOL_B (p_col_offset + 1)
#endif
void Align::Rectangular::ChunkComputeDiff(
	input_char_block_t &local_query,
	const ref_store_t &reference,
	diff_t (&init_row_diff)[MAX_REFERENCE_LENGTH],
	idx_t &p_col_offset, idx_t ck_idx,
	idx_t query_length, idx_t reference_length,
	const bool (&col_pred)[PE_NUM],
	const diff_sm_t sm_match, const diff_sm_t sm_mismatch,
	tb_sink_t &chunk_tbp_out,
	const diff_t u_row0, const bool last_ck, const type_t trk_acc0, const type_t gap,
	ScorePack &trk_max
#ifdef FAST_CHASE
	CHASE_DQ_ARG
#endif
	)
{
	bool predicate[PE_NUM];
	bool row_pred[PE_NUM];
	char_t local_reference[PE_NUM];
	diff_t v_reg[PE_NUM];       // PE k: v of its previous cell (0 = the left column's V = gap before its first cell)
	diff_t u_buff[PE_NUM + 1];  // [0]: u above PE 0 this wavefront; [k+1]: PE k's u of the last wavefront
#pragma HLS array_partition variable = predicate type = complete
#pragma HLS array_partition variable = row_pred type = complete
#pragma HLS array_partition variable = local_query type = complete
#pragma HLS array_partition variable = local_reference type = complete
#pragma HLS array_partition variable = v_reg type = complete
#pragma HLS array_partition variable = u_buff type = complete
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		predicate[k] = false;
		row_pred[k] = false;
		v_reg[k] = 0;
		u_buff[k] = 0;
	}
	u_buff[PE_NUM] = 0;
#ifndef SG_TAP
	ap_uint<PE_NUM> trk_sel = 0;  // one-hot: the PE holding row Q-1 (only in the last strip)
	for (int k = 0; k < PE_NUM; k++)
	{
#pragma HLS unroll
		trk_sel[k] = last_ck && (k == query_length - 1);
	}
#endif
	type_t trk_acc = trk_acc0;

	// DIFF_STEP(I, TBP, IN_REF, IN_MAX, RCH): one wavefront. Without FAST_COLSEL the conditions come from the index I
	// (MapPredicate / ShiftReference, as ChunkCompute); with FAST_COLSEL they are registers computed one iteration
	// ahead (IN_REF = I < reference_length, IN_MAX = I < MAX_REFERENCE_LENGTH, RCH = reference char I from a shifting
	// word register), so no index-driven select feeds the PE array. (DIFF has no column injection to replace.)
#ifdef FAST_COLSEL
#define DIFF_PRED_REF(I, IN_REF, RCH)                                                                         \
		Utils::Array::ShiftRight(row_pred, (IN_REF));                                                         \
		for (int k = 0; k < PE_NUM; k++)                                                                      \
		{                                                                                                     \
			predicate[k] = row_pred[k] && col_pred[k];                                                        \
		}                                                                                                     \
		Utils::Array::ShiftRight<char_t, PE_NUM>(local_reference, (IN_REF) ? (char_t)(RCH) : ZERO_CHAR);
#else
#define DIFF_PRED_REF(I, IN_REF, RCH)                                                                         \
		Align::Rectangular::MapPredicate((I), reference_length, query_length, row_pred, col_pred, predicate); \
		Align::ShiftReference(local_reference, reference, (I), reference_length);
#endif
// DIFF_TRACK(UT, PT): select the u and the valid bit of the tracked PE. An AND-OR reduction over the one-hot
	// trk_sel (balanced tree); an `if (trk_sel[k]) u = ...` loop made HLS build a 128-deep priority select chain
	// (HLS est. 20.4 ns, first probe). The accumulate / compare is done once per iteration below (TRK_UPD1/2).
#ifdef SG_TAP
	// dphls_sg_chase2 SG_TAP: the dead PEs below row Q-1 pass u down unchanged (DiffPEL), so the last PE's output
	// u_buff[PE_NUM] at wavefront w is u(Q-1, w - (PE_NUM-1)) in the last strip, whatever Q mod PE is. The tracked u is
	// that one fixed wire (already the init_row_diff tap) and its cell is valid iff its column w - (PE_NUM-1) is in
	// [0, R): row_pred[PE_NUM-1]. No 128-way select. The recorded p_col is the wavefront's (PE_NUM-1-r) wavefronts
	// after the cell's own; AlignFillChase / AlignStatic subtract that once per pair (SG_TAP_COMP).
#define DIFF_TRACK(UT, PT)                                                                                    \
		UT = u_buff[PE_NUM];                                                                                  \
		PT = last_ck && row_pred[PE_NUM - 1];
#else
#define DIFF_TRACK(UT, PT)                                                                                    \
		for (int k = 0; k < PE_NUM; k++)                                                                      \
		{                                                                                                     \
			UT |= trk_sel[k] ? u_buff[k + 1] : (diff_t)0;                                                     \
			PT |= trk_sel[k] & predicate[k];                                                                  \
		}
#endif
#ifdef SG_TAP
#define DIFF_PE_CALL(K, V_NEW, U_NEW, TBPK) \
			DiffPEL(local_query[K], local_reference[K], v_reg[K], u_in[K], sm_match, sm_mismatch, col_pred[K], V_NEW, U_NEW, TBPK);
#else
#define DIFF_PE_CALL(K, V_NEW, U_NEW, TBPK) \
			DiffPE(local_query[K], local_reference[K], v_reg[K], u_in[K], sm_match, sm_mismatch, V_NEW, U_NEW, TBPK);
#endif
#define DIFF_STEP(I, TBP, IN_REF, IN_MAX, RCH, UT, PT)                                                          \
	{                                                                                                         \
		DIFF_PRED_REF(I, IN_REF, RCH)                                                                         \
		if (IN_MAX)                                                                                           \
		{                                                                                                     \
			if (ck_idx == 0) u_buff[0] = u_row0;                                                              \
			else u_buff[0] = init_row_diff[(I)];                                                              \
		}                                                                                                     \
		diff_t u_in[PE_NUM];                                                                                  \
		for (int k = 0; k < PE_NUM; k++)                                                                      \
		{                                                                                                     \
			u_in[k] = u_buff[k];                                                                              \
		}                                                                                                     \
		for (int k = 0; k < PE_NUM; k++)                                                                      \
		{                                                                                                     \
			diff_t v_new, u_new;                                                                              \
			DIFF_PE_CALL(k, v_new, u_new, TBP[k])                                                             \
			if (row_pred[k]) v_reg[k] = v_new;                                                                \
			u_buff[k + 1] = u_new;                                                                            \
		}                                                                                                     \
		if (predicate[PE_NUM - 1]) init_row_diff[(I) - PE_NUM + 1] = u_buff[PE_NUM];                         \
		DIFF_TRACK(UT, PT)                                                                                    \
	}

	// One tracked step: acc += U (= u + gap) on a valid cell; strict '>' (SG_TRK_CMP) update with that step's p_col.
#define TRK_UPD1(UT, PT, PCOL)                                                                                \
	{                                                                                                         \
		const type_t acc_n = trk_acc + (type_t)(UT) + gap;                                                    \
		if (PT)                                                                                               \
		{                                                                                                     \
			trk_acc = acc_n;                                                                                  \
			if (acc_n SG_TRK_CMP trk_max.score)                                                               \
			{                                                                                                 \
				trk_max.score = acc_n;                                                                        \
				trk_max.p_col = (PCOL);                                                                       \
				trk_max.ck = ck_idx;                                                                          \
			}                                                                                                 \
		}                                                                                                     \
	}
	// Two tracked steps (WF2), same result as TRK_UPD1(a) then TRK_UPD1(b) but with the adds and compares in
	// parallel: s_a, s_b = U or 0; acc_a = acc + s_a, acc_b = acc + (s_a + s_b); b beats the max after a iff
	// acc_b > old max and (a did not update or acc_b > acc_a, i.e. s_b > 0).
#define TRK_UPD2(UA, PA, PCOLA, UB, PB, PCOLB)                                                                \
	{                                                                                                         \
		const type_t s_a = (PA) ? (type_t)((type_t)(UA) + gap) : (type_t)0;                                   \
		const type_t s_b = (PB) ? (type_t)((type_t)(UB) + gap) : (type_t)0;                                   \
		const type_t acc_a = trk_acc + s_a;                                                                   \
		const type_t acc_b = trk_acc + (type_t)(s_a + s_b);                                                   \
		const bool up_a = (PA) && (acc_a SG_TRK_CMP trk_max.score);                                           \
		const bool up_b = (PB) && (acc_b SG_TRK_CMP trk_max.score) && (!up_a || (s_b SG_TRK_CMP (type_t)0));  \
		trk_acc = acc_b;                                                                                      \
		if (up_b)                                                                                             \
		{                                                                                                     \
			trk_max.score = acc_b;                                                                            \
			trk_max.p_col = (PCOLB);                                                                          \
			trk_max.ck = ck_idx;                                                                              \
		}                                                                                                     \
		else if (up_a)                                                                                        \
		{                                                                                                     \
			trk_max.score = acc_a;                                                                            \
			trk_max.p_col = (PCOLA);                                                                          \
			trk_max.ck = ck_idx;                                                                              \
		}                                                                                                     \
	}

	// Four tracked steps (WF4, dphls_sg_chase), same result as four sequential TRK_UPD1 but balanced: all prefix sums
	// and compares in parallel, no chain through the previous step's update. Sequentially, step k updates iff
	// P_k and acc_k > max(M, acc_j of every valid earlier step j) (a valid step either set the max to its acc or was
	// below it), i.e. acc_k > M and, for each valid j < k, acc_k - acc_j = s_{j+1} + .. + s_k > 0 (s = 0 on invalid
	// steps: acc does not move). The last updating step is the winner (= the first step reaching the iteration's
	// maximum, the kernel's smallest-j tie rule). SG_TRK_CMP is used in every compare, so the '>=' mutation is
	// exactly the sequential '>=' (rightmost tie).
#define TRK_UPD4(UA, PA, PCOLA, UB, PB, PCOLB, UC, PC, PCOLC, UD, PD, PCOLD)                                   \
	{                                                                                                         \
		const type_t s_a = (PA) ? (type_t)((type_t)(UA) + gap) : (type_t)0;                                   \
		const type_t s_b = (PB) ? (type_t)((type_t)(UB) + gap) : (type_t)0;                                   \
		const type_t s_c = (PC) ? (type_t)((type_t)(UC) + gap) : (type_t)0;                                   \
		const type_t s_d = (PD) ? (type_t)((type_t)(UD) + gap) : (type_t)0;                                   \
		const type_t s_cd = s_c + s_d;                                                                        \
		const type_t s_bc = s_b + s_c;                                                                        \
		const type_t s_bcd = s_b + s_cd;                                                                      \
		const type_t s_ab = s_a + s_b;                                                                        \
		const type_t acc_a = trk_acc + s_a;                                                                   \
		const type_t acc_b = trk_acc + s_ab;                                                                  \
		const type_t acc_c = trk_acc + (type_t)(s_ab + s_c);                                                  \
		const type_t acc_d = trk_acc + (type_t)(s_ab + s_cd);                                                 \
		const bool up_a = (PA) && (acc_a SG_TRK_CMP trk_max.score);                                           \
		const bool up_b = (PB) && (acc_b SG_TRK_CMP trk_max.score) && (!(PA) || (s_b SG_TRK_CMP (type_t)0));  \
		const bool up_c = (PC) && (acc_c SG_TRK_CMP trk_max.score) && (!(PA) || (s_bc SG_TRK_CMP (type_t)0)) \
						  && (!(PB) || (s_c SG_TRK_CMP (type_t)0));                                           \
		const bool up_d = (PD) && (acc_d SG_TRK_CMP trk_max.score) && (!(PA) || (s_bcd SG_TRK_CMP (type_t)0)) \
						  && (!(PB) || (s_cd SG_TRK_CMP (type_t)0)) && (!(PC) || (s_d SG_TRK_CMP (type_t)0)); \
		trk_acc = acc_d;                                                                                      \
		if (up_d)                                                                                             \
		{                                                                                                     \
			trk_max.score = acc_d;                                                                            \
			trk_max.p_col = (PCOLD);                                                                          \
			trk_max.ck = ck_idx;                                                                              \
		}                                                                                                     \
		else if (up_c)                                                                                        \
		{                                                                                                     \
			trk_max.score = acc_c;                                                                            \
			trk_max.p_col = (PCOLC);                                                                          \
			trk_max.ck = ck_idx;                                                                              \
		}                                                                                                     \
		else if (up_b)                                                                                        \
		{                                                                                                     \
			trk_max.score = acc_b;                                                                            \
			trk_max.p_col = (PCOLB);                                                                          \
			trk_max.ck = ck_idx;                                                                              \
		}                                                                                                     \
		else if (up_a)                                                                                        \
		{                                                                                                     \
			trk_max.score = acc_a;                                                                            \
			trk_max.p_col = (PCOLA);                                                                          \
			trk_max.ck = ck_idx;                                                                              \
		}                                                                                                     \
	}
// WF4 column hooks (mutation test: e.g. -DSG_PCOL_D4=(p_col_offset+2)); p_col_offset is the logical column of step a.
#ifndef SG_PCOL_A4
#define SG_PCOL_A4 (p_col_offset)
#endif
#ifndef SG_PCOL_B4
#define SG_PCOL_B4 (p_col_offset + 1)
#endif
#ifndef SG_PCOL_C4
#define SG_PCOL_C4 (p_col_offset + 2)
#endif
#ifndef SG_PCOL_D4
#define SG_PCOL_D4 (p_col_offset + 3)
#endif

#if defined(SG_TAP) && !defined(SG_TAP_NOTRIP)
	// SG_TAP: every strip runs a full strip's trip (R + PE - 1 wavefronts), so the last query row's u reaches the last
	// PE for every column before the loop ends (cell (r, R-1) at wavefront R-1+PE-1). Only a partial last strip gets
	// longer (by PE-1-r wavefronts, <= PE/4 iterations); its extra words are exactly a full strip's tail words (rows > r
	// are never read). SG_TAP_NOTRIP (mutation): the old trip.
	const idx_t wf_trip = reference_length + (idx_t)PE_NUM - 1;
#else
	const idx_t wf_trip = reference_length + query_length - 1;
#endif
#if defined(FAST_WF4) && !defined(FAST_COLSEL)
#error "FAST_WF4 needs FAST_COLSEL (index-free wavefront loop)"
#elif defined(FAST_WF4) && defined(WF4_C2)
	// WF4_C2 (notes/chase3_p256): the FAST_WF4 loop below with TWO wavefronts per iteration and per store word
	// (WF_C = 2; PE256 x C2 instead of PE128 x C4: same cells per cycle, a 2-cell chain per cycle instead of 4).
	// Padding: the second step of the last iteration may compute column wf_trip (never read; see the WF2 form).
	// TB_TRIM=1: as WF4 with C = 2: physical word of iteration i is ck * (L/2) + ((i/2) mod (L/2)); tail word
	// (i >= L: wavefronts L + 2m + s, m < PE/2) folds onto head word m (wavefronts 2m + s) and takes PEs p <= 2m + s
	// from the head buffer (PE/2 raw words of 2 wavefronts, written at i < PE, read at i >= L).
	static_assert(WF_C == 2, "WF4_C2: WF_C must be 2");
	bool in_ref0 = 0 < reference_length, in_ref1 = 1 < reference_length;
	bool in_max0 = true, in_max1 = true;
	ref_word_t rw_cur = reference[0];  // bits [3:0] = reference chars i, i+1 (i even, REF_W even)
	static_assert(REF_W % 2 == 0, "WF4_C2: the reference word must hold an even number of chars");
#if defined(TB_TRIM) && TB_TRIM == 1
#if defined(WF4_HEADBRAM) || defined(WF4_HEADREG)
#error "WF4_C2: WF4_HEADBRAM / WF4_HEADREG are not ported"
#endif
	static_assert(MAX_REFERENCE_LENGTH % PE_NUM == 0 && MAX_REFERENCE_LENGTH >= 2 * PE_NUM, "WF4_C2 TB_TRIM: L % PE == 0, L >= 2 PE");
#ifdef CHASE_COLWE
	// CHASE_COLWE: per head word only the boundary store column of each slot (the column holding PE 2m + s, TB_CPE PEs,
	// raw 2-bit pointers); the tail word rewrites only the columns at or above it (lower columns keep the head word).
	ap_uint<2 * 2 * TB_CPE> tb_head[PE_NUM / 2];
#else
	ap_uint<2 * 2 * PE_NUM> tb_head[PE_NUM / 2];
#endif
#pragma HLS bind_storage variable = tb_head type = ram_s2p impl = lutram
#endif
Iterating_Wavefronts4:
	for (idx_t i = 0; i < wf_trip; i += 2)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#if defined(TB_TRIM) && TB_TRIM == 1
#pragma HLS dependence variable = tb_head type = inter false
#endif
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = (MAX_REFERENCE_LENGTH + PE_NUM) / 2 max = (MAX_REFERENCE_LENGTH + PE_NUM) / 2
#endif
		tbp_vec_t tbp_a, tbp_b;
#pragma HLS array_partition variable = tbp_a type = complete
#pragma HLS array_partition variable = tbp_b type = complete
		// dphls_sg_dec3: SG last-row tracker on the two steps (as the WF2 form; SG_TAP: the last PE's u, see DIFF_TRACK).
		// Padding step (odd trip, column wf_trip): its tracked column wf_trip - (PE-1) = R (SG_TAP) is not < R, so
		// row_pred[PE_NUM-1] / pt_b are false and the tracker does not move.
		diff_t ut_a = 0, ut_b = 0;
		bool pt_a = false, pt_b = false;
		DIFF_STEP(i, tbp_a, in_ref0, in_max0, rw_cur.range(1, 0), ut_a, pt_a)
		DIFF_STEP(i + 1, tbp_b, in_ref1, in_max1, rw_cur.range(3, 2), ut_b, pt_b)
		TRK_UPD2(ut_a, pt_a, p_col_offset, ut_b, pt_b, SG_PCOL_B)
#if defined(TB_TRIM) && TB_TRIM == 1
		{
			const bool tb_fold = (i >= MAX_REFERENCE_LENGTH);  // tail word: second write to its address in this chunk
			const bool tb_headw = (i < PE_NUM);                // head word: first write to an address that may fold
			const ap_uint<10> hm = (i >> 1) & (PE_NUM / 2 - 1);  // head word m (tail: (i - L) / 2, L % PE == 0)
#ifdef CHASE_COLWE
			ap_uint<4> bc[2];  // boundary store column of slot sl: (2m + sl) / TB_CPE
			chase_en_t en = 0;
			for (int sl = 0; sl < 2; sl++)
			{
#pragma HLS unroll
				bc[sl] = (ap_uint<4>)((2 * hm + sl) / TB_CPE);
				for (int c = 0; c < TB_NCS; c++)
				{
#pragma HLS unroll
#ifdef CHASE_COLWE_MUT
					en[sl * TB_NCS + c] = 1;  // mutation test: the tail rewrites every column (clobbers the lower head columns)
#else
					en[sl * TB_NCS + c] = !tb_fold || (ap_uint<4>)c >= bc[sl];
#endif
				}
			}
			ap_uint<2 * 2 * TB_CPE> hw = 0;
#else
			ap_uint<2 * 2 * PE_NUM> hw = 0;
#endif
			if (tb_fold) hw = tb_head[hm];
			tbp_t mg[2][PE_NUM];
#pragma HLS array_partition variable = mg type = complete dim = 0
			for (int p = 0; p < PE_NUM; p++)
			{
#pragma HLS unroll
				const tbp_t own[2] = {tbp_a[p], tbp_b[p]};
				for (int sl = 0; sl < 2; sl++)
				{
#pragma HLS unroll
#ifdef TB_TRIM_MUT
					mg[sl][p] = own[sl];  // mutation test: no merge (the tail write clobbers the folded head word)
#else
#ifdef CHASE_COLWE
					// store column p / TB_CPE: below the boundary not written; the boundary column merges
					const int cp = p / TB_CPE;
					const int hb = 2 * TB_CPE * sl + 2 * (p - TB_CPE * cp);
					mg[sl][p] = (tb_fold && (ap_uint<4>)cp == bc[sl] && (ap_uint<10>)p <= (ap_uint<10>)(2 * hm + sl)) ? (tbp_t)hw.range(hb + 1, hb) : own[sl];
#else
					const int hb = 2 * PE_NUM * sl + 2 * p;
					mg[sl][p] = (tb_fold && (ap_uint<10>)p <= (ap_uint<10>)(2 * hm + sl)) ? (tbp_t)hw.range(hb + 1, hb) : own[sl];
#endif
#endif
				}
			}
#ifdef CHASE_COLWE
			{
				// boundary column of each slot from its raw wavefront (padded to TB_NCS whole columns)
				ap_uint<2 * TB_CPE * TB_NCS> rp[2];
				rp[0] = TBMem::Raw(tbp_a);
				rp[1] = TBMem::Raw(tbp_b);
				ap_uint<2 * TB_CPE> hc[2];
				for (int sl = 0; sl < 2; sl++)
				{
#pragma HLS unroll
					hc[sl] = 0;
					for (int c = 0; c < TB_NCS; c++)
					{
#pragma HLS unroll
						if (bc[sl] == (ap_uint<4>)c) hc[sl] = rp[sl].range(2 * TB_CPE * c + 2 * TB_CPE - 1, 2 * TB_CPE * c);
					}
				}
				if (tb_headw) tb_head[hm] = (hc[1], hc[0]);
			}
#else
			const TBMem::tb_raw_t ra = TBMem::Raw(tbp_a), rb = TBMem::Raw(tbp_b);
			if (tb_headw) tb_head[hm] = (rb, ra);
#endif
			const tb_word_t w0 = TBMem::Pack(mg[0]), w1 = TBMem::Pack(mg[1]);
			TBMem::WriteW(chunk_tbp_out
#ifdef FAST_CHASE
						  CHASE_DQ
#endif
						  , TB_PADDR(ck_idx, p_col_offset >> 1), (w1, w0)
#ifdef CHASE_COLWE
						  , en
#endif
						  );
		}
#else
		{
			const tb_word_t w0 = TBMem::Pack(tbp_a), w1 = TBMem::Pack(tbp_b);
			TBMem::WriteW(chunk_tbp_out, TB_WADDR(p_col_offset >> 1), (w1, w0));
		}
#endif
		p_col_offset += 2;
		in_ref0 = (i + 2) < reference_length;
		in_ref1 = (i + 3) < reference_length;
		in_max0 = (i + 2) < MAX_REFERENCE_LENGTH;
		in_max1 = (i + 3) < MAX_REFERENCE_LENGTH;
		if (((i + 2) % REF_W) == 0) rw_cur = reference[((i + 2) / REF_W) < REF_WORDS ? (i + 2) / REF_W : 0];
		else rw_cur >>= 4;
	}
#elif defined(FAST_WF4)
	// FAST_WF4 (notes/wf4/NOTES.md): index-free, four wavefronts per iteration ("four cells per PE per cycle"), one
	// store word of four packed wavefronts per iteration. Up to three steps of the last iteration compute columns past
	// the chunk (wf_trip .. wf_trip + 2): never-read padding columns (PE pointers are always 1..3, valid r3 digits);
	// they write no init_row_diff (predicate[PE_NUM-1] is false at column >= wf_trip - PE_NUM + 1 >= reference_length
	// for a full strip, col_pred false otherwise) and no valid cell (a valid cell (p, w) has w < wf_trip), and v/u state
	// is local to the chunk. The padded strip fits the stride: wf_trip <= L + PE - 1, rounded up to a multiple of 4.
	// init_row_diff: reads at i .. i+3 (banks 0..3), writes at i-PE+1 .. i-PE+4 (banks 1,2,3,0): cyclic factor 4.
	bool in_ref0 = 0 < reference_length, in_ref1 = 1 < reference_length;
	bool in_ref2 = 2 < reference_length, in_ref3 = 3 < reference_length;
	bool in_max0 = true, in_max1 = true, in_max2 = true, in_max3 = true;
	ref_word_t rw_cur = reference[0];  // bits [7:0] = reference chars i .. i+3 (i % 4 == 0, REF_W % 4 == 0)
	static_assert(REF_W % 4 == 0, "FAST_WF4: the reference word must hold a multiple of 4 chars");
#if defined(TB_TRIM) && TB_TRIM == 1
	// TB_TRIM=1: logical columns are stride-L (p_col_offset = ck * L + i); physical word of iteration i is
	// ck * (L/4) + ((i/4) mod (L/4)) (TB_PADDR). Tail words (i >= L: wavefronts L + 4m + s, m < PE/4) fold onto head
	// word m (wavefronts 4m + s). Wavefront k = 4m + s holds valid cells only in PEs p <= k (head) and L + k only in
	// PEs p > k (valid column L + k - p < rlen <= L): disjoint, so the tail word takes PEs p <= 4m + s from the head
	// buffer (raw pointers of the PE/4 head words, written at i < PE, read at i >= L, >= L - PE iterations later) and
	// its own pointers elsewhere (thermometer rule). The padding wavefront L + PE - 1 takes every PE from the head.
	ap_uint<4 * 2 * PE_NUM> tb_head[PE_NUM / 4];
#ifdef WF4_HEADBRAM
	// WF4_HEADBRAM: 32 x 1,024 b in BRAM (routed as LUTRAM it was 9.5k LUT of the 32.4k-LUT block). Its address depends
	// only on i, so the registered read sits off the v/u recurrence.
#pragma HLS bind_storage variable = tb_head type = ram_s2p impl = bram
#else
#pragma HLS bind_storage variable = tb_head type = ram_s2p impl = lutram
#endif
#ifdef WF4_HEADREG
	// WF4_HEADREG: the head word is written one iteration late from registers, so the chain end (4th cell's pointers)
	// ends in flip-flops instead of the LUTRAM data inputs (16-block worst-path class 2). The last head word (i = PE-4)
	// lands at i = PE, long before the first tail read (i = L >= 2 PE); if the loop ends first, no fold exists.
	// keep tb_head a LUTRAM: without this HLS turned it into 32 x 1024 registers (32.8k FF) under WF4_HEADREG
#pragma HLS array_partition variable = tb_head off = true
	ap_uint<4 * 2 * PE_NUM> hd_raw = 0;
	ap_uint<9> hd_idx = 0;
	bool hd_pend = false;
	static_assert(MAX_REFERENCE_LENGTH > PE_NUM, "WF4_HEADREG: the last head word must land before the first tail read");
#endif
#endif
Iterating_Wavefronts4:
	for (idx_t i = 0; i < wf_trip; i += 4)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#if defined(TB_TRIM) && TB_TRIM == 1
#pragma HLS dependence variable = tb_head type = inter false
#endif
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = (MAX_REFERENCE_LENGTH + PE_NUM) / 4 max = (MAX_REFERENCE_LENGTH + PE_NUM) / 4
#endif
		tbp_vec_t tbp_a, tbp_b, tbp_c, tbp_d;
#pragma HLS array_partition variable = tbp_a type = complete
#pragma HLS array_partition variable = tbp_b type = complete
#pragma HLS array_partition variable = tbp_c type = complete
#pragma HLS array_partition variable = tbp_d type = complete
		diff_t ut_a = 0, ut_b = 0, ut_c = 0, ut_d = 0;
		bool pt_a = false, pt_b = false, pt_c = false, pt_d = false;
		DIFF_STEP(i, tbp_a, in_ref0, in_max0, rw_cur.range(1, 0), ut_a, pt_a)
		DIFF_STEP(i + 1, tbp_b, in_ref1, in_max1, rw_cur.range(3, 2), ut_b, pt_b)
		DIFF_STEP(i + 2, tbp_c, in_ref2, in_max2, rw_cur.range(5, 4), ut_c, pt_c)
		DIFF_STEP(i + 3, tbp_d, in_ref3, in_max3, rw_cur.range(7, 6), ut_d, pt_d)
		TRK_UPD4(ut_a, pt_a, SG_PCOL_A4, ut_b, pt_b, SG_PCOL_B4, ut_c, pt_c, SG_PCOL_C4, ut_d, pt_d, SG_PCOL_D4)
#if defined(TB_TRIM) && TB_TRIM == 1
		{
			const bool tb_fold = (i >= MAX_REFERENCE_LENGTH);  // tail word: second write to its address in this chunk
			const bool tb_headw = (i < PE_NUM);                // head word: first write to an address that may fold
			const ap_uint<9> hm = (i >> 2) & (PE_NUM / 4 - 1);  // head word m (tail: (i - L) / 4, L % PE == 0)
			ap_uint<4 * 2 * PE_NUM> hw = 0;
			if (tb_fold) hw = tb_head[hm];
			tbp_t mg[4][PE_NUM];
#pragma HLS array_partition variable = mg type = complete dim = 0
			for (int p = 0; p < PE_NUM; p++)
			{
#pragma HLS unroll
				const tbp_t own[4] = {tbp_a[p], tbp_b[p], tbp_c[p], tbp_d[p]};
				for (int sl = 0; sl < 4; sl++)
				{
#pragma HLS unroll
#ifdef TB_TRIM_MUT
					mg[sl][p] = own[sl];  // mutation test: no merge (the tail write clobbers the folded head word)
#else
					const int hb = 2 * PE_NUM * sl + 2 * p;
					mg[sl][p] = (tb_fold && (ap_uint<9>)p <= (ap_uint<9>)(4 * hm + sl)) ? (tbp_t)hw.range(hb + 1, hb) : own[sl];
#endif
				}
			}
#ifdef WF4_HEADREG
			if (hd_pend) tb_head[hd_idx] = hd_raw;
			hd_pend = tb_headw;
			hd_idx = hm;
			hd_raw = (TBMem::Raw(tbp_d), TBMem::Raw(tbp_c), TBMem::Raw(tbp_b), TBMem::Raw(tbp_a));
#else
			if (tb_headw) tb_head[hm] = (TBMem::Raw(tbp_d), TBMem::Raw(tbp_c), TBMem::Raw(tbp_b), TBMem::Raw(tbp_a));
#endif
			TBMem::Write4(chunk_tbp_out
#ifdef FAST_CHASE
						  CHASE_DQ
#endif
						  , TB_PADDR(ck_idx, p_col_offset >> 2), TBMem::Pack(mg[0]), TBMem::Pack(mg[1]),
						  TBMem::Pack(mg[2]), TBMem::Pack(mg[3]));
		}
#else
		TBMem::Write4(chunk_tbp_out, TB_WADDR(p_col_offset >> 2), TBMem::Pack(tbp_a), TBMem::Pack(tbp_b),
					  TBMem::Pack(tbp_c), TBMem::Pack(tbp_d));
#endif
		p_col_offset += 4;
		in_ref0 = (i + 4) < reference_length;
		in_ref1 = (i + 5) < reference_length;
		in_ref2 = (i + 6) < reference_length;
		in_ref3 = (i + 7) < reference_length;
		in_max0 = (i + 4) < MAX_REFERENCE_LENGTH;
		in_max1 = (i + 5) < MAX_REFERENCE_LENGTH;
		in_max2 = (i + 6) < MAX_REFERENCE_LENGTH;
		in_max3 = (i + 7) < MAX_REFERENCE_LENGTH;
		if (((i + 4) % REF_W) == 0) rw_cur = reference[((i + 4) / REF_W) < REF_WORDS ? (i + 4) / REF_W : 0];
		else rw_cur >>= 8;
	}
#elif defined(FAST_WF2) && defined(FAST_COLSEL)
	// index-free WF2: both steps every iteration. The second step of the last iteration (i + 1 == wf_trip, odd trip
	// count) computes one column past the chunk: its pointers are a never-read padding column (PE pointers are
	// always 1..3, valid digits for both packers, as the explicit padding of 1s in the indexed form), it does not
	// write init_row_diff (predicate[PE_NUM-1] is false there: column wf_trip-PE_NUM+1 >= reference_length for a
	// full strip, col_pred false otherwise), and v/u state is local to the chunk.
	bool in_ref0 = 0 < reference_length, in_ref1 = 1 < reference_length;
	bool in_max0 = true, in_max1 = true;
	ref_word_t rw_cur = reference[0];  // bits [3:0] = reference chars i, i+1 (i even, REF_W even)
Iterating_Wavefronts2:
	for (idx_t i = 0; i < wf_trip; i += 2)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = (MAX_REFERENCE_LENGTH + PE_NUM) / 2 max = (MAX_REFERENCE_LENGTH + PE_NUM) / 2
#endif
		tbp_vec_t tbp_a, tbp_b;
#pragma HLS array_partition variable = tbp_a type = complete
#pragma HLS array_partition variable = tbp_b type = complete
		diff_t ut_a = 0, ut_b = 0;
		bool pt_a = false, pt_b = false;
		DIFF_STEP(i, tbp_a, in_ref0, in_max0, rw_cur.range(1, 0), ut_a, pt_a)
		DIFF_STEP(i + 1, tbp_b, in_ref1, in_max1, rw_cur.range(3, 2), ut_b, pt_b)
		TRK_UPD2(ut_a, pt_a, p_col_offset, ut_b, pt_b, SG_PCOL_B)
		TBMem::Write2(chunk_tbp_out, p_col_offset, TBMem::Pack(tbp_a), TBMem::Pack(tbp_b));
		p_col_offset += 2;
		in_ref0 = (i + 2) < reference_length;
		in_ref1 = (i + 3) < reference_length;
		in_max0 = (i + 2) < MAX_REFERENCE_LENGTH;
		in_max1 = (i + 3) < MAX_REFERENCE_LENGTH;
		if (((i + 2) % REF_W) == 0) rw_cur = reference[((i + 2) / REF_W) < REF_WORDS ? (i + 2) / REF_W : 0];
		else rw_cur >>= 4;
	}
#elif defined(FAST_WF2)
Iterating_Wavefronts2:
	for (idx_t i = 0; i < wf_trip; i += 2)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = (MAX_REFERENCE_LENGTH + PE_NUM) / 2 max = (MAX_REFERENCE_LENGTH + PE_NUM) / 2
#endif
		tbp_vec_t tbp_a, tbp_b;
#pragma HLS array_partition variable = tbp_a type = complete
#pragma HLS array_partition variable = tbp_b type = complete
		diff_t ut_a = 0, ut_b = 0;
		bool pt_a = false, pt_b = false;
		DIFF_STEP(i, tbp_a, 0, (i < MAX_REFERENCE_LENGTH), 0, ut_a, pt_a)
		if (i + 1 < wf_trip)
		{
			DIFF_STEP(i + 1, tbp_b, 0, (i + 1 < MAX_REFERENCE_LENGTH), 0, ut_b, pt_b)
		}
		else
		{
			for (int k = 0; k < PE_NUM; k++)
			{
#pragma HLS unroll
				tbp_b[k] = (tbp_t)1;  // padding column (never read): a valid digit for the r3 packer
			}
		}
		TRK_UPD2(ut_a, pt_a, p_col_offset, ut_b, pt_b, SG_PCOL_B)
		TBMem::Write2(chunk_tbp_out, p_col_offset, TBMem::Pack(tbp_a), TBMem::Pack(tbp_b));
		p_col_offset += 2;
	}
#elif defined(FAST_COLSEL)
	bool in_ref = 0 < reference_length;
	bool in_max = true;
	ref_word_t rw_cur = reference[0];  // bits [1:0] = reference char i
Iterating_Wavefronts:
	for (idx_t i = 0; i < wf_trip; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#endif
		tbp_vec_t tbp_out;
#pragma HLS array_partition variable = tbp_out type = complete
		diff_t ut = 0;
		bool pt = false;
		DIFF_STEP(i, tbp_out, in_ref, in_max, rw_cur.range(1, 0), ut, pt)
		TRK_UPD1(ut, pt, p_col_offset)
		Align::ArrangeTBP(tbp_out, p_col_offset, predicate, chunk_tbp_out);
		p_col_offset++;
		in_ref = (i + 1) < reference_length;
		in_max = (i + 1) < MAX_REFERENCE_LENGTH;
		if (((i + 1) % REF_W) == 0) rw_cur = reference[((i + 1) / REF_W) < REF_WORDS ? (i + 1) / REF_W : 0];
		else rw_cur >>= 2;
	}
#else
Iterating_Wavefronts:
	for (idx_t i = 0; i < wf_trip; i++)
	{
#pragma HLS pipeline II = 1
#pragma HLS dependence variable = init_row_diff type = inter direction = RAW false
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = MAX_REFERENCE_LENGTH + PE_NUM - 1 max = MAX_REFERENCE_LENGTH + PE_NUM - 1
#endif
		tbp_vec_t tbp_out;
#pragma HLS array_partition variable = tbp_out type = complete
		diff_t ut = 0;
		bool pt = false;
		DIFF_STEP(i, tbp_out, 0, (i < MAX_REFERENCE_LENGTH), 0, ut, pt)
		TRK_UPD1(ut, pt, p_col_offset)
		Align::ArrangeTBP(tbp_out, p_col_offset, predicate, chunk_tbp_out);
		p_col_offset++;
	}
#endif
#undef DIFF_PRED_REF
#undef DIFF_STEP
#undef DIFF_TRACK
#undef TRK_UPD1
#undef TRK_UPD2
#undef TRK_UPD4
}
#endif // FAST_DIFF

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
		if (packs[i].score > max_score)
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

#ifndef FAST_CHASE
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
#ifdef FAST_DIFF
	diff_t init_row_score[MAX_REFERENCE_LENGTH];  // u of the previous strip's last row
	const diff_sm_t sm_match = DiffSm(penalties.match.to_int(), penalties.linear_gap.to_int());
	const diff_sm_t sm_mismatch = DiffSm(penalties.mismatch.to_int(), penalties.linear_gap.to_int());
	// semi-global: chunk 0's row above is H(-1,j) = 0, i.e. U = 0, u = -gap (DiffRow0; SG_UROW0 = mutation hook)
#ifdef SG_UROW0
	const diff_t u_row0 = SG_UROW0;
#else
	const diff_t u_row0 = DiffRow0(penalties.linear_gap.to_int());
#endif
	const type_t trk_acc0 = (type_t)(query_length * penalties.linear_gap.to_int());  // H(Q-1,-1) = Q*gap
#else
	score_vec_t init_row_score[MAX_REFERENCE_LENGTH];
#endif
#ifndef NO_TRACEBACK
	tb_mem_t tbp_matrix;
#endif
	bool col_pred[PE_NUM];
#ifdef FAST_CHUNK
#pragma HLS array_partition variable = col_pred type = complete
#endif

#pragma HLS bind_storage variable = init_row_score type = ram_t2p impl = bram
#ifdef FAST_WF2
#pragma HLS array_partition variable = init_row_score type = cyclic factor = WF_C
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
#elif TB_IMPL == 2 && defined(TB_II) && TB_II == 3 && defined(TB_S2P)
// chasing-store probe: simple dual port (fill writes on one port while the traceback reads on the other)
#pragma HLS bind_storage variable = tbp_matrix type = ram_s2p impl = uram latency = 3
#elif TB_IMPL == 2 && defined(TB_II) && TB_II == 3
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = uram latency = 3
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
#ifdef SG_MAX1
#pragma HLS array_partition variable=local_max type=complete
#endif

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
#elif defined(FAST_INIT)
	type_t col_acc = 0;
#endif

Iterating_Chunks:
	for (idx_t i = 0, ic = 0, p_col_offsets = 0; i < query_length; i += PE_NUM, ic++, p_col_offsets += TB_CK_STRIDE)
	{
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = CK_NUM max = CK_NUM
#endif
		idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);

#if defined(FAST_CHUNK)
		Align::PrepareLocalsChunk<PE_NUM>(query, local_query, col_pred, local_query_length, i);
#elif defined(FAST_INIT)
		Align::PrepareLocalsFast<PE_NUM>(query, local_query, col_acc, penalties.linear_gap, local_init_col_score, col_pred, local_query_length, i);
#elif defined(FAST_IO)
		Align::PrepareLocalsFast<PE_NUM>(query, local_query, init_col_score, local_init_col_score, col_pred, local_query_length, i);
#else
		Align::PrepareLocals<PE_NUM>(query, local_query, init_col_score, local_init_col_score, col_pred, local_query_length, i); // Prepare the local query and the local column scores
#endif

        p_cols = p_col_offsets;

#ifdef FAST_DIFF
		Align::Rectangular::ChunkComputeDiff(local_query, reference, init_row_score, p_cols, ic, local_query_length,
			reference_length, col_pred, sm_match, sm_mismatch, tbp_matrix,
			u_row0, i + local_query_length == query_length, trk_acc0, penalties.linear_gap, local_max[0]);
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
			, tbp_matrix
#endif
#ifdef CMAKEDEBUG
			, debugger
#endif
		);
#endif // FAST_DIFF

	}
	
    idx_t max_pe;
#ifdef SG_MAX1
	// dphls_semiglobal_fast: single last-row tracker (slot 0); the PE is the one holding row query_length-1, which
	// is the PE the upstream reduction selects (all other packs stay NINF). With FAST_DIFF slot 0 is filled by the
	// difference tracker in ChunkComputeDiff, otherwise by the kernel's UpdatePEMaximum.
	maximum = local_max[0];
	max_pe = (query_length - 1) % PE_NUM;
#if defined(SG_TAP) && defined(FAST_DIFF)
	maximum.p_col = maximum.p_col - (idx_t)(SG_TAP_COMP - max_pe);  // SG_TAP: back to the cell's own wavefront
#endif
#else
	Align::FindMax::ReductionMaxScores(local_max, maximum, max_pe);
#endif

	// >>> Traceback >>>
	tb_i = maximum.ck * PE_NUM + max_pe;
	tb_j = maximum.p_col - maximum.ck * TB_CK_STRIDE - max_pe;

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
#if defined(FAST_TBWIN)
	TbWin::TracebackWin(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j, tb_len);
#elif defined(FAST_TBOUT) && FAST_TBOUT == 3
	Traceback::TracebackFixedSizePacked<TB_VCW>(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j, tb_len);
#else
	Traceback::TracebackFixedSize<TB_VCW>(tbp_matrix, tb_out, maximum.ck, max_pe, maximum.p_col, tb_i, tb_j
#ifdef FAST_TBOUT
		, tb_len
#endif
	);
#endif
#endif

}
#endif // !FAST_CHASE

#ifdef FAST_CHASE
#if !defined(SG_MAX1)
#error "dphls_sg_chase: FAST_CHASE is the semi-global port and needs SG_MAX1"
#endif
#if !defined(FAST_DIFF) || !defined(FAST_CHUNK) || !defined(FAST_INIT) || defined(LOCAL_TRANSITION_MATRIX) || defined(CMAKEDEBUG) || defined(SCORED) || defined(NO_TRACEBACK)
#error "FAST_CHASE supports the FAST_DIFF + FAST_CHUNK + FAST_INIT global-linear configuration only"
#endif
// FAST_CHASE (notes/chase/NOTES.md): AlignStatic's fill half (FAST_DIFF path, same calls in the same order). The
// store words go to the owner process through `wq`, followed by an in-band `last` marker; the traceback start
// (chunk, PE, logical column, virtual i/j) goes to the caller for the next step's traceback. do_fill = false (the
// extra last step of a call) sends the marker only.
void Align::Rectangular::AlignFillChase(
	const qry_store_t &query,
	const ref_store_t &reference,
	const idx_t query_length,
	const idx_t reference_length,
	const Penalties &penalties,
	const bool do_fill,
	tb_sink_t &wq CHASE_DQ_ARG CHASE_GQ_ARG,
	int &tb_ck, int &tb_pe, int &tb_col, idx_t &tb_i, idx_t &tb_j)
{
#pragma HLS inline off
#ifdef CHASE_GRANT
	ap_uint<6> n_gr = 0;
#endif
	if (do_fill)
	{
		diff_t init_row_score[MAX_REFERENCE_LENGTH];  // u of the previous strip's last row
		const diff_sm_t sm_match = DiffSm(penalties.match.to_int(), penalties.linear_gap.to_int());
		const diff_sm_t sm_mismatch = DiffSm(penalties.mismatch.to_int(), penalties.linear_gap.to_int());
		bool col_pred[PE_NUM];
#pragma HLS array_partition variable = col_pred type = complete
#pragma HLS bind_storage variable = init_row_score type = ram_t2p impl = bram
#pragma HLS array_partition variable = init_row_score type = cyclic factor = WF_C
		idx_t p_cols;
		ScorePack maximum;
		ScorePack local_max[PE_NUM];
#pragma HLS aggregate variable = local_max
#pragma HLS array_partition variable = local_max type = complete
		ALIGN_TYPE::InitializeMaxScores(local_max, query_length, reference_length);
		// dphls_sg_chase (semi-global, as dphls_sg_diff AlignStatic): chunk 0's row above is H(-1,j) = 0 -> u = -gap;
		// the last-row tracker starts at H(Q-1,-1) = Q*gap and fills local_max[0] (SG_MAX1).
#ifdef SG_UROW0
		const diff_t u_row0 = SG_UROW0;
#else
		const diff_t u_row0 = DiffRow0(penalties.linear_gap.to_int());
#endif
		const type_t trk_acc0 = (type_t)(query_length * penalties.linear_gap.to_int());
		char_t local_query[PE_NUM];
	Iterating_Chunks:
		for (idx_t i = 0, ic = 0, p_col_offsets = 0; i < query_length; i += PE_NUM, ic++, p_col_offsets += TB_CK_STRIDE)
		{
#if defined(CHASE_GRANT) && defined(__SYNTHESIS__)
			// strip ic's slot is free (CHASE_GRANT). notes/chase3: the token (always 1) feeds the strip index passed to
			// ChunkComputeDiff, so the call cannot start before the read. Without this data dependence HLS scheduled the
			// read in the call's completion state (gq and wq are unrelated streams): every strip was written before its
			// grant was taken -> the fill ran one strip ahead of the interlock (mix 315/10k wrong on the card).
			const ap_uint<1> g_tok = gq.read();
			const idx_t ic_g = ic + (idx_t)g_tok - 1;
			n_gr++;
#else
			const idx_t ic_g = ic;
#endif
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = CK_NUM max = CK_NUM
#endif
			idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);
			Align::PrepareLocalsChunk<PE_NUM>(query, local_query, col_pred, local_query_length, i);
			p_cols = p_col_offsets;
			Align::Rectangular::ChunkComputeDiff(local_query, reference, init_row_score, p_cols, ic_g, local_query_length,
				reference_length, col_pred, sm_match, sm_mismatch, wq,
				u_row0, i + local_query_length == query_length, trk_acc0, penalties.linear_gap, local_max[0] CHASE_DQ);
		}
		// SG_MAX1: the single last-row tracker (slot 0); the PE holding row Q-1
		maximum = local_max[0];
		const idx_t max_pe = (query_length - 1) % PE_NUM;
#ifdef SG_TAP
		// SG_TAP: the tracker saw the cell (Q-1, j) at the last PE, PE_NUM-1-max_pe wavefronts after its own wavefront
		maximum.p_col = maximum.p_col - (idx_t)(SG_TAP_COMP - max_pe);
#endif
		tb_i = maximum.ck * PE_NUM + max_pe;
		tb_j = maximum.p_col - maximum.ck * TB_CK_STRIDE - max_pe;
		tb_ck = maximum.ck;
		tb_pe = max_pe;
		tb_col = maximum.p_col;
	}
#if defined(CHASE_GRANT) && defined(__SYNTHESIS__)
	// drain the unused grants (the traceback has then left every slot; the step ends no earlier anyway)
ChaseGrantDrain:
	for (; n_gr < CK_NUM; n_gr++)
		gq.read();
#endif
	chase_w_t m;
	m.addr = 0;
#ifndef CHASE_SPLIT
	m.w = 0;
#endif
	m.last = true;
#ifdef CHASE_COLWE
	m.en = 0;
#endif
	wq.write(m);
}
#endif // FAST_CHASE

#ifdef FAST_DBUF
#if !defined(FAST_INIT) || !defined(FAST_CHUNK) || defined(LOCAL_TRANSITION_MATRIX) || defined(CMAKEDEBUG) || defined(SCORED) || defined(NO_TRACEBACK)
#error "FAST_DBUF supports the global-linear FAST_INIT + FAST_CHUNK configuration only"
#endif
#if defined(FAST_WF4) || (defined(TB_TRIM) && TB_TRIM)
#error "FAST_DBUF is not ported to FAST_WF4 / TB_TRIM"
#endif
// AlignStatic above up to the traceback start, for that configuration (same calls, same order).
void Align::Rectangular::AlignFill(
	const qry_store_t &query,
	const ref_store_t &reference,
	const idx_t query_length,
	const idx_t reference_length,
	const Penalties &penalties,
	tb_mem_t &tbp_matrix,
	int &tb_ck, int &tb_pe, int &tb_col, idx_t &tb_i, idx_t &tb_j)
{
	score_vec_t init_row_score[MAX_REFERENCE_LENGTH];
	bool col_pred[PE_NUM];
#pragma HLS array_partition variable = col_pred type = complete
#pragma HLS bind_storage variable = init_row_score type = ram_t2p impl = bram
#ifdef FAST_WF2
#pragma HLS array_partition variable = init_row_score type = cyclic factor = 2
#endif

	idx_t p_cols;
	ScorePack maximum;
	ScorePack local_max[PE_NUM];
#pragma HLS aggregate variable=local_max
	ALIGN_TYPE::InitializeMaxScores(local_max, query_length, reference_length);

	char_t local_query[PE_NUM];
	chunk_col_scores_inf_t local_init_col_score;
	local_init_col_score[PE_NUM] = score_vec_t(0);
	score_vec_t col_carry = score_vec_t(0);

Iterating_Chunks:
	for (idx_t i = 0, ic = 0, p_col_offsets = 0; i < query_length; i += PE_NUM, ic++, p_col_offsets += TB_CK_STRIDE)
	{
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = CK_NUM max = CK_NUM
#endif
		idx_t local_query_length = ((idx_t)PE_NUM < query_length - i) ? (idx_t)PE_NUM : (idx_t)(query_length - i);
		Align::PrepareLocalsChunk<PE_NUM>(query, local_query, col_pred, local_query_length, i);
		p_cols = p_col_offsets;
		Align::Rectangular::ChunkCompute(i, local_query, reference, local_init_col_score, init_row_score, col_carry,
			p_cols, ic, query_length, local_query_length, reference_length, col_pred, penalties, local_max, tbp_matrix);
	}

	idx_t max_pe;
	Align::FindMax::ReductionMaxScores(local_max, maximum, max_pe);
	tb_i = maximum.ck * PE_NUM + max_pe;
	tb_j = maximum.p_col - maximum.ck * TB_CK_STRIDE - max_pe;
	tb_ck = maximum.ck;
	tb_pe = max_pe;
	tb_col = maximum.p_col;
}
#endif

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
#elif TB_IMPL == 2 && defined(TB_II) && TB_II == 3 && defined(TB_S2P)
// chasing-store probe: simple dual port (fill writes on one port while the traceback reads on the other)
#pragma HLS bind_storage variable = tbp_matrix type = ram_s2p impl = uram latency = 3
#elif TB_IMPL == 2 && defined(TB_II) && TB_II == 3
#pragma HLS bind_storage variable = tbp_matrix type = ram_1p impl = uram latency = 3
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
