// dphls_affine_fast FAST_INIT hooks for global affine (Gotoh), included by include/fast.h when FAST_INIT is set.
// The stock InitializeScores (kernel_global_affine.cpp Helper::InitRow/InitCol) does, per index k = 0, 1, ...:
//     gap = open (once);  gap += extend;  row[k] = {0, gap, NINF};  col[k] = {NINF, gap, 0}
// FAST_INIT computes the same values on the fly with the same type_t additions in the same order:
// FastInitReset = "gap = open", FastInitStep = "gap += extend", then FastInitRow/FastInitCol build the vector.
// The row accumulator restarts in every ChunkCompute call (it is only read in chunk 0); the column accumulator
// persists across chunks (row idx+i of the query uses step idx+i+1).
#ifndef DP_HLS_FAST_INIT_HOOKS_H
#define DP_HLS_FAST_INIT_HOOKS_H

struct FastInitAcc
{
    type_t g;
};

inline void FastInitReset(FastInitAcc &a, const Penalties &p)
{
#pragma HLS inline
#ifdef FAST_MUT_ACC0
    a.g = 0; // mutation test only: wrong seed (global-linear style); must break the csim gate
#else
    a.g = p.open;
#endif
}

inline void FastInitStep(FastInitAcc &a, const Penalties &p)
{
#pragma HLS inline
    a.g += p.extend;
}

inline score_vec_t FastInitRow(const FastInitAcc &a)
{
#pragma HLS inline
    return score_vec_t({0, a.g, NINF});
}

inline score_vec_t FastInitCol(const FastInitAcc &a)
{
#pragma HLS inline
    return score_vec_t({NINF, a.g, 0});
}

#endif
