#ifndef TRACEBACK_H
#define TRACEBACK_H

#include "dp_hls_common.h"
#include "frontend.h"
#include "tb_mem.h"
#include <hls_stream.h>
#include <hls_vector.h>

#ifdef CMAKEDEBUG
#include "debug.h"
#endif // DEBUG

using namespace hls;

namespace Traceback
{
    /**
     * @brief Traceback function. It extract the traceback path from a matrix of traceback pointers.
     *
     * @param max_row : Row index of the maximum element to start the traceback.
     * @param max_col : Column index of the maximum element to start the traceback.
     */
    void Traceback(
        tbp_t (&tbmat)[MAX_QUERY_LENGTH][MAX_REFERENCE_LENGTH],
        tbr_t (&traceback_out)[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH],
        const int max_row, const int max_col); // starting index to traceback

    /**
     * @brief Traceback function. It extract the traceback path from a matrix of traceback pointers.
     *
     * @param max_row : Row index of the maximum element to start the traceback.
     * @param max_col : Column index of the maximum element to start the traceback.
     */
    void TracebackOptimized(
        tbp_t (&tbmat)[PE_NUM][TBMEM_SIZE],
        traceback_buf_t(&traceback_out),
        idx_t (&ck_start_col)[MAX_QUERY_LENGTH / PE_NUM],           // chunk start index
        idx_t (&ck_end_col)[MAX_QUERY_LENGTH / PE_NUM],             // chunk end index
        int ck_idx, int pe_idx, int col_idx, int v_row, int v_col); // starting index to traceback

    template <int VIRTUAL_CHUNK_WIDTH>
    void NextAddressFixedSize(
        tbr_t &nav,
        int &chunk, int &pe, int &col, int &v_row, int &v_col)
    {
#ifdef CMAKEDEBUG
        int nav_int = nav.to_int();
        // cout << "col: " << col << ", pe: " << pe << ", chunk: " << chunk << ", v_row: " << v_row << ", v_col " << v_col << ", nav_int: " << nav_int << endl;
#endif

#if defined(TB_SPEC_NEXT) && TB_SPEC_NEXT
        // Same next-address function, restructured so that every candidate (left / up / diagonal) is computed
        // from the registered (pe, col, chunk) in parallel with the pointer read; the decoded pointer then only
        // drives a final select instead of feeding the column subtractors (traceback address recurrence).
        const bool wrap = (pe == 0);
        const int col_up = wrap ? col - VIRTUAL_CHUNK_WIDTH : col - 1;
        const int col_dg = wrap ? col - 1 - VIRTUAL_CHUNK_WIDTH : col - 2;
        const int pe_up = wrap ? PE_NUM - 1 : pe - 1;
        const int ck_up = wrap ? chunk - 1 : chunk;
        if (v_row <= 0 || v_col <= 0)
        {
            nav = AL_END;
        }
        else if (nav == AL_INS)
        {
            col = col - 1;
            v_col--;
        }
        else if (nav == AL_DEL)
        {
            col = col_up;
            pe = pe_up;
            chunk = ck_up;
            v_row--;
        }
        else if (nav == AL_MMI)
        {
            col = col_dg;
            pe = pe_up;
            chunk = ck_up;
            v_row--;
            v_col--;
        }
        else if (nav == AL_NULL)
        {
        }
        else
        {
            nav = AL_END;
        }
        return;
#endif
        // Check the condition based on the virtual row and column
        if (v_row <= 0 || v_col <= 0)
        {
            nav = AL_END;
        }
        else if (nav == AL_INS)
        { // Moving left
            col--;
            v_col--;
        }
        else if (nav == AL_DEL)
        { // Moving up
            if (pe == 0)
            {
                pe = PE_NUM - 1;
                col -= VIRTUAL_CHUNK_WIDTH;
                chunk--;
            }
            else
            {
                col--;
                pe--;
            }
            v_row--;
        }
        else if (nav == AL_MMI)
        {
            // Moving Diagonal
            // Moving diagonal is a combination of moving left and moving up

            col--;

            if (pe == 0)
            {
                pe = PE_NUM - 1;
                col -= VIRTUAL_CHUNK_WIDTH;
                chunk--;
            }
            else
            {
                col--;
                pe--;
            }
            v_row--;
            v_col--;
        }
        else if (nav == AL_NULL)
        {
            // Skip a cycle and do nothing
        }
        else
        {
            // Stop Condition Set by User
            // In this case the Stopping Flag is manually set by the user
            // that want to early stop the traceback. For example, in the
            // local alignment, the traceback will stop if the scores reaches 0.
            nav = AL_END; // Just repeat the last write
        }
    }

    template <int CHUNK_WIDTH>
    void TracebackFixedSize(
        tb_mem_t &tbmat,
        traceback_buf_t(&traceback_out),
        int ck_idx, int pe_idx, int col_idx, int v_row, int v_col
#if SW_ORIGIN
        , const org_t origin  // (b): stop at the path's origin (coordinates, never a decoded pointer)
#endif
#if SW_RUNSCORE
        , const qry_store_t &qry, const ref_store_t &ref,
        const Penalties &pen, const type_t h_end  // (a): stop when the running score H_end - sum(moves) hits 0
#endif
#ifdef FAST_TBOUT
        , idx_t &tb_len
#endif
        )
    {
#if SW_RUNSCORE
        type_t h = h_end;
#endif

        int pe = pe_idx; // row index, but in tbmat
        int col = col_idx;
        int chunk = ck_idx;

        int w_id = 0;              // write idx
        tbr_t navigation = AL_MMI; // current write value

        TB_STATE state;
        ALIGN_TYPE::Traceback::StateInit(TBMem::Read(tbmat, pe, col), state);

        TracebackLoop:
        while (navigation != AL_END) // Now solely this flag determines whether to stop the traceback.
        {
#if defined(TB_II) && TB_II == 2
// Fmax probe (notes/fmax/ANALYSIS.md item 5): relax the URAM -> decode -> next-address recurrence to two cycles.
#pragma HLS PIPELINE II = 2
#else
#pragma HLS PIPELINE II = 1
#endif
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP max = FAST_TB_TRIP
#endif

            tbp_t tbptr = TBMem::Read(tbmat, pe, col); // Want to represented by the symbol rather than pointer

            // User define mapping from a pointer and current state to
            // one of the Del, Ins, Match/Mismatch, or End to the next state.
            ALIGN_TYPE::Traceback::StateMapping(tbptr, state, navigation);
#if SW_ORIGIN == 1
            // The origin cell emits AL_END exactly where the stock kernel read an END pointer. A sentinel origin
            // (path reaches row 0 / column 0 first) never matches; the boundary check in NextAddress stops it.
            const bool at_origin = !origin[SW_ORG_BITS - 1] &&
                                   v_row == (int)origin.range(SW_OI_BITS + SW_OJ_BITS - 1, SW_OJ_BITS) &&
                                   v_col == (int)origin.range(SW_OJ_BITS - 1, 0);
            if (at_origin) navigation = AL_END;
#elif SW_ORIGIN == 2
            if ((org_t)(v_row + v_col) == origin) navigation = AL_END;  // v_row + v_col <= MAXQ+MAXR-2 < sentinel
#endif
#if SW_RUNSCORE
            // Running score of the current cell; under "0 wins ties" H == 0 <=> END (convention change, see notes).
            if (h == (type_t)0)
                navigation = AL_END;
            else
                h -= (navigation == AL_MMI) ? ((FastCharAt<QRY_W, QRY_WORDS>(qry, v_row) == FastCharAt<REF_W, REF_WORDS>(ref, v_col)) ? pen.match : pen.mismatch) : pen.linear_gap;
#endif
            traceback_out[w_id++] = navigation;
            Traceback::NextAddressFixedSize<CHUNK_WIDTH>(navigation, chunk, pe, col, v_row, v_col);
        }
        traceback_out[w_id] = AL_END;
#ifdef FAST_TBOUT
        tb_len = w_id + 1; // entries written, including the AL_END terminator
#endif
    }

#if defined(FAST_TBOUT) && FAST_TBOUT == 3
    /**
     * dphls_fast FAST_TBOUT=3: TracebackFixedSize with the path stored packed, FAST_TB_ROWS_PER_BEAT 3-bit codes per
     * word (entry w_id at word w_id / RPB, bits 3*(w_id % RPB)). The current word is assembled in a register (byte
     * lane select by w_id % RPB) and stored when full; the terminator's word is stored after the loop. The pointer
     * read / StateMapping / NextAddress recurrence is unchanged.
     */
    template <int CHUNK_WIDTH>
    void TracebackFixedSizePacked(
        tb_mem_t &tbmat,
        tb_out_t &traceback_out,
        int ck_idx, int pe_idx, int col_idx, int v_row, int v_col,
        idx_t &tb_len)
    {
        int pe = pe_idx;
        int col = col_idx;
        int chunk = ck_idx;

        int w_id = 0;
        tbr_t navigation = AL_MMI;
        tbo_word_t acc = 0;
        tbr_t nav_prev = AL_END;

        TB_STATE state;
        ALIGN_TYPE::Traceback::StateInit(TBMem::Read(tbmat, pe, col), state);

        TracebackLoop:
        while (navigation != AL_END)
        {
#if defined(TB_II) && TB_II == 2
#pragma HLS PIPELINE II = 2
#else
#pragma HLS PIPELINE II = 1
#endif
#ifdef FAST_TRIPCOUNT
#pragma HLS loop_tripcount min = FAST_TB_TRIP max = FAST_TB_TRIP
#endif
            tbp_t tbptr = TBMem::Read(tbmat, pe, col);
            ALIGN_TYPE::Traceback::StateMapping(tbptr, state, navigation);
            // pack the *previous* step's code (registered), so the word assembly stays off the
            // pointer -> navigation -> next-address path of this iteration
#ifdef FAST_TB3_GUARD
            if (w_id > 0)
            {
                const int pl = (w_id - 1) % FAST_TB_ROWS_PER_BEAT;
                acc.range(3 * pl + 2, 3 * pl) = nav_prev;
                if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[(w_id - 1) / FAST_TB_ROWS_PER_BEAT] = acc;
            }
#else
            {
                // unguarded: in the first iteration (t1 = -1) lane RPB-1 of word 0 gets a placeholder and word 0 is
                // stored early; both are overwritten later (word 0 is always stored again, by step RPB or the tail)
                const int t1 = w_id - 1;
                const int pl = t1 & (FAST_TB_ROWS_PER_BEAT - 1);
                acc.range(3 * pl + 2, 3 * pl) = nav_prev;
                if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[t1 < 0 ? 0 : t1 / FAST_TB_ROWS_PER_BEAT] = acc;
            }
#endif
            nav_prev = navigation;
            w_id++;
            Traceback::NextAddressFixedSize<CHUNK_WIDTH>(navigation, chunk, pe, col, v_row, v_col);
        }
        // last step's code (the loop runs at least once), then the terminator; lanes after it keep stale codes
        // (readers stop at AL_END)
        const int pl = (w_id - 1) % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * pl + 2, 3 * pl) = nav_prev;
        if (pl == FAST_TB_ROWS_PER_BEAT - 1) traceback_out[(w_id - 1) / FAST_TB_ROWS_PER_BEAT] = acc;
        const int lane = w_id % FAST_TB_ROWS_PER_BEAT;
        acc.range(3 * lane + 2, 3 * lane) = AL_END;
        traceback_out[w_id / FAST_TB_ROWS_PER_BEAT] = acc;
        tb_len = w_id + 1;
    }
#endif

    /**
     * @brief A traceback pointer to coordinate mapping function.
     * The traceback function is implemeted as a state machine. The state represents the
     * matrix the traceback is tracing in. To increase the customizability, the function
     * that maps a traceback pointer with it's current state to the next coordinate and
     * the state the next step goes to shall be overrite by the user.
     *
     * @param tbp : A traceback pointer
     * @param state : The state of the traceback at the pointer.
     * @param row : Row index of the poiner.
     * @param column : Column index of the pointer.
     */
    void pointer_to_coordinate(tbp_t tbp, TB_STATE &state, int &row, int &column);

    /**
     * @brief Function used to set the initial state of the traceback,
     * according to the ruls of the traceback pointer set by the user.
     *
     * @param tbp : initial traceback pointer.
     */
    void state_initial(tbp_t tbp, TB_STATE &state);

    /**
     * @brief Private helper function that extract the direction bit of the traceback pointer
     *
     * @param tbp : Traceback Pointer.
     */
    tbp_t extract_direction(tbp_t tbp);

    /**
     * @param state : Current state of the state machine.
     * @return Number corresponding to the traceback navigation.
     */
    tbr_t state_to_path(TB_STATE state);

    void NextAddress(tbr_t &nagivation,
                     idx_t (&ck_start_idx)[CK_NUM],
                     idx_t (&ck_end_idx)[CK_NUM],
                     int &chunk, int &pe, int &col, int &v_row, int &v_col);
}

#endif