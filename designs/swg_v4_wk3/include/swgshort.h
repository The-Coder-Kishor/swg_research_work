// dphls_swg_v2 (notes/swg_v2/NOTES.md): run-time scoring admission of the SWG v2 kernel. Used by the testbench and the
// KB host (host/host_la_evloop_short.cpp built with -I dphls_swg_v2/include); the kernel itself does not check.
// Widths (src/short_top.cpp): V / U ap_int<SWGS_W> holding [open + extend, max(match, mismatch) - (open + extend)];
// a / b ap_uint<SWGS_ABW> saturated at -open + 1; cell arithmetic ap_int<8>; H ap_uint<SWGS_HB>; clamp test on
// hin < 16 needs -(open + extend) <= 15.
#ifndef SWGSHORT_H
#define SWGSHORT_H
#define SWGS_W 5
#define SWGS_ABW 3
#define SWGS_HB 11
inline bool SwgShortFits(int match, int mismatch, int open, int extend, int L)
{
    if (open > 0 || extend > 0) return false;
    const int oe = open + extend, A = match > mismatch ? match : mismatch;
    if (oe == 0) return false;
    const int hi = (1 << (SWGS_W - 1)) - 1, lo = -(1 << (SWGS_W - 1));
    if (A - oe > hi || oe < lo) return false;               // V, U
    if (1 - open > (1 << SWGS_ABW) - 1) return false;       // a, b saturation value
    if (-oe > 15) return false;                             // clamp decided on hin < 16
    if (2 * oe - 1 < -128 || A - 2 * oe > 127) return false; // 8-bit cell arithmetic
    if ((long)L * A >= (1L << SWGS_HB)) return false;       // H
    return true;
}
#endif
