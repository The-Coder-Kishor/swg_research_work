// pk_fmt.h (dphls_short4_io, notes/pcie_io/NOTES.md): the packed PCIe formats of SHORT_PK_IN / SHORT_PK_OUT as plain
// byte-buffer code (no HLS types), shared by the testbench (tb/tb_global_linear.cpp) and the XRT host
// (host/host_gl_io_evloop.cpp), so csim / cosim check the same pack / unpack the card host uses.
// Byte k of a buffer = bits [8k, 8k+8) of the beat train (AXI little-endian byte order).
//   Input (per hardware batch of NB pairs, one array each for queries / references): base x of pair j is base
//     n = j * L + x of the batch, at bits 2 (n % 4) of byte n / 4 (A0 C1 G2 T3; positions >= the length are 0).
//     A batch takes in_batch_bytes(NB, L) bytes (whole 64-byte beats).
//   Output (per batch): path code k of pair j at bits 2 (k % 4) of byte 8 g + (k % 32) / 4, g = (k / 32) * NB + j.
//     Codes 1..3, 0 = past the path (the terminator). A batch takes out_batch_bytes(NB, TBL) bytes, TBL = Lq + Lr.
#ifndef PK_FMT_H
#define PK_FMT_H
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace pkf {
inline size_t in_batch_bytes(int nb, int L) { return ((size_t)nb * L / 4 + 63) / 64 * 64; }
inline size_t out_batch_bytes(int nb, int tbl) { return (size_t)nb * tbl / 4; }
inline uint8_t base2(char b) { return b == 'C' ? 1 : b == 'G' ? 2 : b == 'T' ? 3 : 0; }

// ASCII table (A/C/G/T, anything else 0), for the fast host path
struct Lut {
    uint8_t v[256];
    Lut() { for (int i = 0; i < 256; i++) v[i] = base2((char)i); }
};
inline const Lut &lut() { static const Lut l; return l; }

// Pack one sequence (n bases, n <= L, L % 4 == 0) into pair j's L / 4 bytes of a batch buffer (writes all L / 4 bytes).
inline void pack_seq(uint8_t *batch, int j, int L, const char *s, int n) {
    const uint8_t *t = lut().v;
    uint8_t *d = batch + (size_t)j * (L / 4);
    int x = 0;
    for (; x + 4 <= n; x += 4)
        *d++ = (uint8_t)(t[(uint8_t)s[x]] | t[(uint8_t)s[x + 1]] << 2 | t[(uint8_t)s[x + 2]] << 4 | t[(uint8_t)s[x + 3]] << 6);
    if (x < n) {
        uint8_t v = 0;
        for (int k = 0; x + k < n; k++) v |= t[(uint8_t)s[x + k]] << (2 * k);
        *d++ = v;
        x += 4;
    }
    for (; x < L; x += 4) *d++ = 0;
}

inline int code_at(const uint8_t *batch, int nb, int j, int k) {
    return (batch[8 * ((size_t)(k / 32) * nb + j) + (k % 32) / 4] >> (2 * (k % 4))) & 3;
}

// Unpack pair j's path into dst as one byte per code (1..3) followed by the terminating 0 (if within tbl codes).
// Returns the number of bytes written (codes + terminator). Same content the 1-byte format gives up to its first 0.
inline int unpack_path(const uint8_t *batch, int nb, int tbl, int j, uint8_t *dst) {
    int k = 0;
    for (int w = 0; w < tbl / 32; w++) {
        uint64_t v;
        std::memcpy(&v, batch + 8 * ((size_t)w * nb + j), 8);
        for (int o = 0; o < 32; o++, k++) {
            const uint8_t c = (uint8_t)(v & 3);
            dst[k] = c;
            if (c == 0) return k + 1;
            v >>= 2;
        }
    }
    return k;
}
}  // namespace pkf
#endif
