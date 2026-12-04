// Host-side decoder + traceback for the E7 (traceback-to-HBM) kernel dump.
// Dump of one alignment = concatenation (LSB first) of W-bit wavefront words, chunk after chunk;
// chunk c has R + rows_c - 1 words; word t of chunk c holds PE p's pointer for cell (c*PE+p, t-p).
// Binary (scheme 1): PE p at bits [2p+1:2p]. Radix-3 (scheme 2): byte p/5, digit p%5, value = digit+1.
// Traceback = DP-HLS TracebackFixedSize semantics (same as tools/nw_ref.cpp). Returns the nav stream
// as a digit string incl. the terminating '0'.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace tbhbm {
inline int get_bits(const uint8_t *buf, long bitpos, int nbits) {
    int v = 0;
    for (int i = 0; i < nbits; i++) v |= ((buf[(bitpos + i) >> 3] >> ((bitpos + i) & 7)) & 1) << i;
    return v;
}
inline std::string traceback(const uint8_t *dump, int Q, int R, int PE, int scheme) {
    const int W = scheme == 1 ? 2 * PE : 8 * ((PE + 4) / 5);
    std::vector<uint8_t> ptr((size_t)Q * R, 0);
    long word = 0;
    for (int c = 0; c * PE < Q; c++) {
        const int rows = std::min(PE, Q - c * PE), nw = R + rows - 1;
        for (int t = 0; t < nw; t++, word++) {
            for (int p = 0; p < rows; p++) {
                const int col = t - p;
                if (col < 0 || col >= R) continue;
                int v;
                if (scheme == 1) v = get_bits(dump, word * W + 2 * p, 2);
                else {
                    int b = get_bits(dump, word * W + 8 * (p / 5), 8);
                    for (int k = 0; k < p % 5; k++) b /= 3;
                    v = b % 3 + 1;
                }
                ptr[(size_t)(c * PE + p) * R + col] = v;
            }
        }
    }
    std::string s;
    int vr = Q - 1, vc = R - 1;
    while (true) {
        const int p = ptr[(size_t)vr * R + vc];
        const char nav = p == 1 ? '1' : p == 2 ? '2' : p == 3 ? '3' : '0';
        s.push_back(nav);
        if (nav == '0' || vr <= 0 || vc <= 0) break;
        if (nav == '1') vc--; else if (nav == '3') vr--; else { vr--; vc--; }
    }
    s.push_back('0');
    return s;
}
inline long dump_bytes(int Q, int R, int PE, int scheme) {  // bytes actually written (whole 64-B beats)
    const int W = scheme == 1 ? 2 * PE : 8 * ((PE + 4) / 5);
    long nw = 0;
    for (int c = 0; c * PE < Q; c++) nw += R + std::min(PE, Q - c * PE) - 1;
    return ((nw * W + 511) / 512) * 64;
}
}
