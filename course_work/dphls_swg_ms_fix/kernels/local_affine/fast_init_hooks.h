// dphls_swg_diff FAST_INIT hooks for local affine (included by include/fast.h when FAST_INIT is set).
// Stock LocalAffine::InitializeScores: row -1 = {I 0, H 0, D NINF}, column -1 = {I NINF, H 0, D 0} (constants; no
// accumulator). The FAST_ADIFF wavefront loop does not use these (its local boundary is built into
// ChunkComputeADiff: V = 0, U = 0, x = y = open+extend, flags 0); they keep the non-ADiff code paths compiling with the
// stock values.
#ifndef DP_HLS_FAST_INIT_HOOKS_H
#define DP_HLS_FAST_INIT_HOOKS_H

struct FastInitAcc
{
    type_t g;
};

inline void FastInitReset(FastInitAcc &a, const Penalties &p)
{
#pragma HLS inline
    a.g = 0;
}

inline void FastInitStep(FastInitAcc &a, const Penalties &p)
{
#pragma HLS inline
}

inline score_vec_t FastInitRow(const FastInitAcc &a)
{
#pragma HLS inline
    return score_vec_t({(type_t)0, (type_t)0, (type_t)NINF});
}

inline score_vec_t FastInitCol(const FastInitAcc &a)
{
#pragma HLS inline
    return score_vec_t({(type_t)NINF, (type_t)0, (type_t)0});
}

#endif
