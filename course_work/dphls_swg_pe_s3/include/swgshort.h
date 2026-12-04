// dphls_swg_short (notes/swg_short/NOTES.md): run-time scoring admission of the SWG-short kernel (local affine
// difference cell, 5-bit differences, 11-bit absolute D0 / H, clamp folded into s' with s_lo <= 0). Used by the
// testbench and the KB host (host/host_la_evloop_short.cpp); the kernel itself does not check.
//   - affdiff.h SWGDiffScoringFits at FAST_ADIFF_W = 5: open, extend <= 0, open + extend != 0, u / v / x / y in 5 bits,
//     ci / cd / z / s' / t in 6 bits, z - ci in 7 bits;
//   - L * max(match, mismatch) < 1024 (D0 / H are ap_int<11>);
//   - min(match, mismatch) <= 0 (the clamp candidate t = max(-D0, s_lo) assumes s_lo <= 0).
#ifndef SWGSHORT_H
#define SWGSHORT_H
#ifndef SWGS_W // [dphls_swg_pe_s] W = 4 (notes/swg_pe); -DSWGS_W=5 with -DAW=5 -DSWGPE_OFF for the old kernel
#define SWGS_W 4
#endif
#define SWGS_HB 11
inline bool SwgShortFits(int match, int mismatch, int open, int extend, int L)
{
    if (open > 0 || extend > 0) return false;
    const int oe = open + extend, A = match > mismatch ? match : mismatch, mn = match < mismatch ? match : mismatch;
    if (oe == 0) return false;
    const int hi = (1 << (SWGS_W - 1)) - 1, lo = -(1 << (SWGS_W - 1));
    if (A - oe > hi || oe < lo) return false;                // u, v, x, y
    if (A > 2 * hi + 1 || 2 * oe - 1 < 2 * lo) return false; // ci, cd, z, s', t, s_lo
    if (A - 2 * oe > 4 * hi + 3) return false;               // z - ci
    if ((long)L * A >= (1L << (SWGS_HB - 1))) return false;   // D0 / H
    if (mn > 0) return false;                                // s_lo <= 0
    return true;
}
#endif
