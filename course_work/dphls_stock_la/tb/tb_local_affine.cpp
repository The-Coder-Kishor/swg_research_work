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

static char_t base_to_num(char b) {
    switch (b) { case 'A': return 0; case 'C': return 1; case 'G': return 2; case 'T': return 3; default: return 0; }
}

static char_t q_buf[MAX_QUERY_LENGTH][N_BLOCKS];
static char_t r_buf[MAX_REFERENCE_LENGTH][N_BLOCKS];
#ifdef FAST_IO
static ap_uint<FAST_BEAT_BITS> q_beats[N_BLOCKS * FAST_QBEATS];
static ap_uint<FAST_BEAT_BITS> r_beats[N_BLOCKS * FAST_RBEATS];
template <int L, int NBEAT>
static void to_block_major(const char_t (&rows)[L][N_BLOCKS], ap_uint<FAST_BEAT_BITS> (&beats)[NBEAT]) {
    for (int j = 0; j < N_BLOCKS; j++)
        for (int x = 0; x < L; x++) {
            const long byte = (long)j * L + x;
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
static ap_uint<FAST_BEAT_BITS> tb_beats[FAST_TB_BEATS];
#define TB_OUT tb_beats
static int tb_at(int k, int b) {
    const long byte = (long)k * N_BLOCKS + b;
    return tb_beats[byte / FAST_BEAT_BYTES].range(8 * (byte % FAST_BEAT_BYTES) + 7, 8 * (byte % FAST_BEAT_BYTES)).to_int() & 7;
}
#else
static tbr_t tb_streams[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH][N_BLOCKS];
#define TB_OUT tb_streams
static int tb_at(int k, int b) { return tb_streams[k][b].to_int(); }
#endif

int main(int argc, char **argv) {
    const char *pairs_path = argc > 1 ? argv[1] : getenv("TB_PAIRS");
    const char *out_path = argc > 2 ? argv[2] : getenv("TB_OUT");
    int match = argc > 6 ? atoi(argv[3]) : 2, mismatch = argc > 6 ? atoi(argv[4]) : -3, open = argc > 6 ? atoi(argv[5]) : -2,
        extend = argc > 6 ? atoi(argv[6]) : -1;
    long max_pairs = argc > 7 ? atol(argv[7]) : -1;
    if (!pairs_path || !out_path) { std::fprintf(stderr, "usage: tb pairs out [match mismatch open extend] [max_pairs]\n"); return 2; }

    std::ifstream fi(pairs_path);
    std::vector<std::pair<std::string, std::string>> pairs;
    std::string q, r;
    while (fi >> q >> r) {
        if ((int)q.size() > MAX_QUERY_LENGTH || (int)r.size() > MAX_REFERENCE_LENGTH) { std::fprintf(stderr, "pair too long\n"); return 3; }
        pairs.emplace_back(q, r);
        if (max_pairs > 0 && (long)pairs.size() >= max_pairs) break;
    }
    std::ofstream fo(out_path);

    Penalties pen[N_BLOCKS];
    for (int b = 0; b < N_BLOCKS; b++) { pen[b].open = open; pen[b].extend = extend; pen[b].mismatch = mismatch; pen[b].match = match; pen[b].linear_gap = 0; }

    for (size_t base = 0; base < pairs.size(); base += N_BLOCKS) {
        idx_t ql[N_BLOCKS], rl[N_BLOCKS], tbi[N_BLOCKS], tbj[N_BLOCKS];
#ifdef SCORED
        type_t sc[N_BLOCKS];
#endif
        int nb = 0;
        for (int b = 0; b < N_BLOCKS; b++) {
            const auto &p = pairs[base + b < pairs.size() ? base + b : base];
            if (base + b < pairs.size()) nb++;
            ql[b] = p.first.size(); rl[b] = p.second.size();
            for (int i = 0; i < MAX_QUERY_LENGTH; i++) q_buf[i][b] = i < (int)p.first.size() ? base_to_num(p.first[i]) : char_t(0);
            for (int i = 0; i < MAX_REFERENCE_LENGTH; i++) r_buf[i][b] = i < (int)p.second.size() ? base_to_num(p.second[i]) : char_t(0);
        }
#ifdef FAST_IO
        to_block_major(q_buf, q_beats);
        to_block_major(r_buf, r_beats);
#endif
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, TB_OUT
#ifdef SCORED
                                  , sc
#endif
        );
        for (int b = 0; b < nb; b++) {
#ifdef SCORED
            fo << (base + b) << ' ' << sc[b].to_int() << ' ' << tbi[b] << ' ' << tbj[b] << " 0 ";
#else
            fo << (base + b) << " 0 " << tbi[b] << ' ' << tbj[b] << " 0 ";
#endif
            for (int k = 0; k < MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH; k++) {
                int v = tb_at(k, b);
                fo << v;
                if (v == 0) break;
            }
            fo << '\n';
        }
    }
    std::cout << "TB done: " << pairs.size() << " pairs" << std::endl;
    return 0;
}
