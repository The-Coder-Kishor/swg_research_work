// dphls_swg_short copy of dphls_swg_lean2/tb/tb_local_affine.cpp: admission = include/swgshort.h (SWGS_NOCHECK=1 skips).
// File-driven C-sim testbench for DP-HLS local affine (Smith-Waterman-Gotoh); copy of tb_local_linear.cpp with the
// 5-field affine Penalties struct (open, extend, mismatch, match, linear_gap = 0). Compiled unchanged against the
// unmodified upstream framework (third_party/DP-HLS src/include) for the stock oracle.
// Original header:
// File-driven C-sim testbench for DP-HLS local linear (Smith-Waterman), stock or END-free variants.
// Reads pairs ("QUERY REFERENCE" per line), runs seq_align_multiple_static in batches of N_BLOCKS and writes
// one line per pair: "<id> <score> <tb_i> <tb_j> 0 <stream-up-to-AL_END>" (score = 0 unless built with -DSCORED).
// The same file is compiled against the unmodified framework (dphls/ + upstream kernel files) for the oracle
// and against dphls_local/ for the variants, so the two output files can be diffed byte for byte.
// dphls_local_fast copy: adds the dphls_fast I/O layouts (FAST_IO block-major 512-bit input beats, FAST_TBOUT>=2
// 512-bit output beats), same code as dphls_fast/tb/tb_global_linear.cpp.
// Usage: tb <pairs.txt> <out.txt> [match mismatch open extend] [max_pairs]
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "params.h"
#include "seq_align_multiple.h"
#include "swgshort.h"

static char_t base_to_num(char b) {
    switch (b) { case 'A': return 0; case 'C': return 1; case 'G': return 2; case 'T': return 3; default: return 0; }
}

static char_t q_buf[MAX_QUERY_LENGTH][N_BLOCKS];
static char_t r_buf[MAX_REFERENCE_LENGTH][N_BLOCKS];
#ifdef FAST_IO
static ap_uint<FAST_BEAT_BITS> q_beats[FAST_KBM * N_BLOCKS * FAST_QBEATS];
static ap_uint<FAST_BEAT_BITS> r_beats[FAST_KBM * N_BLOCKS * FAST_RBEATS];
template <int L, int NBEAT>
static void to_block_major(const char_t (&rows)[L][N_BLOCKS], ap_uint<FAST_BEAT_BITS> (&beats)[NBEAT], int kb) {
    for (int j = 0; j < N_BLOCKS; j++)
        for (int x = 0; x < L; x++) {
            const long byte = ((long)kb * N_BLOCKS + j) * L + x;  // FAST_KB: batch kb follows batch kb-1
            beats[byte / FAST_BEAT_BYTES].range(8 * (byte % FAST_BEAT_BYTES) + 7, 8 * (byte % FAST_BEAT_BYTES)) = (unsigned)rows[x][j];
        }
}
#define TB_Q q_beats
#define TB_R r_beats
#else
#define TB_Q q_buf
#define TB_R r_buf
#endif
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
static ap_uint<FAST_BEAT_BITS> tb_beats[FAST_KBM * FAST_TB_BEATS];
#define TB_OUT tb_beats
static int tb_at(int k, int b, int kb = 0) {
    const long byte = (long)kb * FAST_TB_BEATS * FAST_BEAT_BYTES + (long)k * N_BLOCKS + b;
    return tb_beats[byte / FAST_BEAT_BYTES].range(8 * (byte % FAST_BEAT_BYTES) + 7, 8 * (byte % FAST_BEAT_BYTES)).to_int() & 7;
}
#else
static tbr_t tb_streams[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH][N_BLOCKS];
#define TB_OUT tb_streams
static int tb_at(int k, int b, int kb = 0) { return tb_streams[k][b].to_int(); }
#endif

int main(int argc, char **argv) {
    const char *pairs_path = argc > 1 ? argv[1] : getenv("TB_PAIRS");
    const char *out_path = argc > 2 ? argv[2] : getenv("TB_OUT");
    int match = argc > 6 ? atoi(argv[3]) : 2, mismatch = argc > 6 ? atoi(argv[4]) : -3, open = argc > 6 ? atoi(argv[5]) : -2,
        extend = argc > 6 ? atoi(argv[6]) : -1;
    long max_pairs = argc > 7 ? atol(argv[7]) : -1;
    if (!pairs_path || !out_path) { std::fprintf(stderr, "usage: tb pairs out [match mismatch open extend] [max_pairs]\n"); return 2; }
#if defined(TB_RELOC) && TB_RELOC
    // [dphls_swg_diff] relocation admission (host side; notes/swg_diff/NOTES.md gate 0b): lemma A (8-code bin) needs
    // open <= 0, extend <= 0; the r3 6-code store also needs lemma B, which for local_affine (per-step extension =
    // extend) is mismatch > 2 * extend. RELOC_NOCHECK=1 skips it (necessity test only).
    {
        bool ok = open <= 0 && extend <= 0;
#if TB_SCHEME == 2
        ok = ok && (mismatch > 2 * extend);
#endif
        if (!ok && !getenv("RELOC_NOCHECK")) {
            std::fprintf(stderr, "RELOC_REFUSED: scoring %d/%d/%d/%d violates the %s condition\n", match, mismatch, open,
                         extend, TB_SCHEME == 2 ? "6-code local (open<=0, extend<=0, mismatch>2*extend)" : "8-code (open<=0, extend<=0)");
            return 3;
        }
    }
#endif
    // dphls_swg_short admission (include/swgshort.h); SWGS_NOCHECK=1 skips it (necessity test only)
    if (!SwgShortFits(match, mismatch, open, extend, MAX_QUERY_LENGTH > MAX_REFERENCE_LENGTH ? MAX_QUERY_LENGTH : MAX_REFERENCE_LENGTH) && !getenv("SWGS_NOCHECK")) {
        std::fprintf(stderr, "SWGS_REFUSED: scoring %d/%d/%d/%d not admitted (swgshort.h SwgShortFits)\n", match, mismatch, open, extend);
        return 3;
    }

    std::ifstream fi(pairs_path);
    std::vector<std::pair<std::string, std::string>> pairs;
    std::string q, r;
    while (fi >> q >> r) {
        if ((int)q.size() > MAX_QUERY_LENGTH || (int)r.size() > MAX_REFERENCE_LENGTH) { std::fprintf(stderr, "pair too long\n"); return 3; }
        pairs.emplace_back(q, r);
        if (max_pairs > 0 && (long)pairs.size() >= max_pairs) break;
    }
    std::ofstream fo(out_path);

    static Penalties pen[FAST_KBM * N_BLOCKS];
    for (int b = 0; b < FAST_KBM * N_BLOCKS; b++) { pen[b].open = open; pen[b].extend = extend; pen[b].mismatch = mismatch; pen[b].match = match; pen[b].linear_gap = 0; }

    // [dphls_swg_fast] FAST_KB: up to FAST_KB_MAX batches per kernel call (fewer in the last call); otherwise one per call.
    long n_drop = 0;
    static idx_t ql[FAST_KBM * N_BLOCKS], rl[FAST_KBM * N_BLOCKS], tbi[FAST_KBM * N_BLOCKS], tbj[FAST_KBM * N_BLOCKS];
    for (size_t base = 0; base < pairs.size(); base += (size_t)N_BLOCKS * FAST_KBM) {
#ifdef SCORED
        type_t sc[N_BLOCKS];
#endif
        int nkb = 0, nb[FAST_KBM];
        for (int kb = 0; kb < FAST_KBM && base + (size_t)kb * N_BLOCKS < pairs.size(); kb++, nkb++) {
            const size_t bb = base + (size_t)kb * N_BLOCKS;
            nb[kb] = 0;
            for (int b = 0; b < N_BLOCKS; b++) {
                // pad an incomplete last batch by repeating pair 0 of the batch (output ignored)
                const auto &p = pairs[bb + b < pairs.size() ? bb + b : bb];
                if (bb + b < pairs.size()) nb[kb]++;
                ql[kb * N_BLOCKS + b] = p.first.size(); rl[kb * N_BLOCKS + b] = p.second.size();
                for (int i = 0; i < MAX_QUERY_LENGTH; i++) q_buf[i][b] = i < (int)p.first.size() ? base_to_num(p.first[i]) : char_t(0);
                for (int i = 0; i < MAX_REFERENCE_LENGTH; i++) r_buf[i][b] = i < (int)p.second.size() ? base_to_num(p.second[i]) : char_t(0);
            }
#ifdef FAST_IO
            to_block_major(q_buf, q_beats, kb);
            to_block_major(r_buf, r_beats, kb);
#endif
        }
#if SHORT_AXIW_WIDE
        {
            // [dphls_swg_pe_s3] SHORT_AXIW_WIDE: tb_is / tb_js come as 512-bit beats (32 x idx_t, same byte layout)
            static ap_uint<512> tbiw[SHORT_TBW_BEATS], tbjw[SHORT_TBW_BEATS];
            seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbiw, tbjw, TB_OUT, nkb);
            for (int i = 0; i < nkb * N_BLOCKS; i++) {
                tbi[i] = (idx_t)(short)(ap_uint<16>)tbiw[i / 32].range(16 * (i % 32) + 15, 16 * (i % 32));
                tbj[i] = (idx_t)(short)(ap_uint<16>)tbjw[i / 32].range(16 * (i % 32) + 15, 16 * (i % 32));
            }
        }
#else
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, TB_OUT
#ifdef SCORED
                                  , sc
#endif
#ifdef FAST_KB
                                  , nkb
#endif
        );
#endif
        for (int kb = 0; kb < nkb; kb++)
            for (int b = 0; b < nb[kb]; b++) {
                const int x = kb * N_BLOCKS + b;
#ifdef SCORED
                fo << (base + x) << ' ' << sc[b].to_int() << ' ' << tbi[x] << ' ' << tbj[x] << " 0 ";
#else
                if (tbi[x] < 0) n_drop++; // swg_short3: tb_i bit 15 = the fill's sticky drop flag
                fo << (base + x) << " 0 " << tbi[x] << ' ' << tbj[x] << " 0 ";
#endif
                for (int k = 0; k < MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH; k++) {
                    int v = tb_at(k, b, kb);
                    fo << v;
                    if (v == 0) break;
                }
                fo << '\n';
            }
    }
    std::cout << "TB done: " << pairs.size() << " pairs" << std::endl;
    if (n_drop) { std::fprintf(stderr, "SWGS_DROP pairs=%ld (tb_i bit 15 set)\n", n_drop); return 4; }
    return 0;
}
