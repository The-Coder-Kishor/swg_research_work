// File-driven C-sim / co-sim testbench for DP-HLS Kernel #1 (Global Linear).
// Reads pairs ("QUERY REFERENCE" per line), runs seq_align_multiple_static in batches of N_BLOCKS,
// writes one line per pair in the oracle format: "<id> 0 <tb_i> <tb_j> 0 <stream-up-to-AL_END>".
// Usage: tb <pairs.txt> <out.txt> [match mismatch gap] [max_pairs]
// Env fallbacks (cosim cannot pass argv easily): TB_PAIRS, TB_OUT, TB_MAXPAIRS.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "params.h"
#include "seq_align_multiple.h"
#ifdef FAST_DIFF
#include "diff.h"
#endif

static char_t base_to_num(char b) {
    switch (b) { case 'A': return 0; case 'C': return 1; case 'G': return 2; case 'T': return 3; default: return 0; }
}

// static: large for long sequences / many blocks
static char_t q_buf[MAX_QUERY_LENGTH][N_BLOCKS];
static char_t r_buf[MAX_REFERENCE_LENGTH][N_BLOCKS];
#ifdef FAST_IO
// dphls_fast FAST_IO: block-major bytes (block j's sequence at bytes [j*L, (j+1)*L)), 64 bytes per beat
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
#endif
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
// same byte layout as tbr_t[2L][N_B] (byte k*N_B + b), packed into 512-bit beats
static ap_uint<FAST_BEAT_BITS> tb_beats[FAST_KBM * FAST_TB_BEATS];
static int tb_at(int k, int b, int kb = 0) {
    const long byte = (long)kb * FAST_TB_BEATS * FAST_BEAT_BYTES + (long)k * N_BLOCKS + b;
    return tb_beats[byte / FAST_BEAT_BYTES].range(8 * (byte % FAST_BEAT_BYTES) + 7, 8 * (byte % FAST_BEAT_BYTES)).to_int() & 7;
}
#else
static tbr_t tb_streams[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH][N_BLOCKS];
static int tb_at(int k, int b, int kb = 0) { return tb_streams[k][b].to_int(); }
#endif

int main(int argc, char **argv) {
    const char *pairs_path = argc > 1 ? argv[1] : getenv("TB_PAIRS");
    const char *out_path = argc > 2 ? argv[2] : getenv("TB_OUT");
    int match = argc > 5 ? atoi(argv[3]) : 2, mismatch = argc > 5 ? atoi(argv[4]) : -3, gap = argc > 5 ? atoi(argv[5]) : -1;
    long max_pairs = argc > 6 ? atol(argv[6]) : (getenv("TB_MAXPAIRS") ? atol(getenv("TB_MAXPAIRS")) : -1);
    if (!pairs_path || !out_path) { std::fprintf(stderr, "usage: tb pairs out [match mismatch gap] [max_pairs]\n"); return 2; }
#ifdef FAST_DIFF
    // host-side admission check of the difference PE (diff.h): max(match, mismatch) - 2*gap <= 2^FAST_DIFF_W - 1
    if (!DiffScoringFits(match, mismatch, gap)) {
        std::fprintf(stderr, "FAST_DIFF: scoring %d/%d/%d needs max(a,b)-2g=%d > %d (FAST_DIFF_W=%d); rejected\n", match,
                     mismatch, gap, (match > mismatch ? match : mismatch) - 2 * gap, (1 << FAST_DIFF_W) - 1, FAST_DIFF_W);
        return 3;
    }
#endif

    std::ifstream fi(pairs_path);
    std::vector<std::pair<std::string, std::string>> pairs;
    std::string q, r;
    while (fi >> q >> r) {
        if ((int)q.size() > MAX_QUERY_LENGTH || (int)r.size() > MAX_REFERENCE_LENGTH) continue;  // caller filters
        // short150: the engine holds Lq <= PE_NUM rows and Lr <= SHORT_SL (default PE_NUM) columns; I/O layout may be longer
        if ((int)q.size() > PE_NUM || (int)r.size() > PE_NUM) { std::fprintf(stderr, "SHORT150_TOO_LONG %zu %zu > PE %d\n", q.size(), r.size(), PE_NUM); return 5; }
        pairs.emplace_back(q, r);
        if (max_pairs > 0 && (long)pairs.size() >= max_pairs) break;
    }
    std::ofstream fo(out_path);

    Penalties pen[FAST_KBM * N_BLOCKS];
    for (int b = 0; b < FAST_KBM * N_BLOCKS; b++) { pen[b].match = match; pen[b].mismatch = mismatch; pen[b].linear_gap = gap; }

    // FAST_KB: up to FAST_KB_MAX batches per kernel call (fewer in the last call); otherwise one batch per call.
    long n_drop = 0; // short4: tb_i bit 15 = the fill's sticky drop flag
    static idx_t ql[FAST_KBM * N_BLOCKS], rl[FAST_KBM * N_BLOCKS], tbi[FAST_KBM * N_BLOCKS], tbj[FAST_KBM * N_BLOCKS];
    for (size_t base = 0; base < pairs.size(); base += (size_t)N_BLOCKS * FAST_KBM) {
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
#ifdef FAST_IO
#define TB_Q q_beats
#define TB_R r_beats
#else
#define TB_Q q_buf
#define TB_R r_buf
#endif
#if defined(FAST_KB) && SHORT_AXIW_WIDE
        {
            // dphls_short4_clk SHORT_AXIW_WIDE: tb_is / tb_js come as 512-bit beats (32 x idx_t, same byte layout)
            static ap_uint<512> tbiw[SHORT_TBW_BEATS], tbjw[SHORT_TBW_BEATS];
            seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbiw, tbjw, tb_beats, nkb);
            for (int i = 0; i < nkb * N_BLOCKS; i++) {
                tbi[i] = (idx_t)(short)(ap_uint<16>)tbiw[i / 32].range(16 * (i % 32) + 15, 16 * (i % 32));
                tbj[i] = (idx_t)(short)(ap_uint<16>)tbjw[i / 32].range(16 * (i % 32) + 15, 16 * (i % 32));
            }
        }
#elif defined(FAST_KB)
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, tb_beats, nkb);
#elif defined(FAST_TBOUT) && FAST_TBOUT >= 2
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, tb_beats);
#else
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, tb_streams);
#endif
        for (int kb = 0; kb < nkb; kb++)
            for (int b = 0; b < nb[kb]; b++) {
                if (tbi[kb * N_BLOCKS + b] < 0) n_drop++;
                fo << (base + (size_t)kb * N_BLOCKS + b) << " 0 " << tbi[kb * N_BLOCKS + b] << ' ' << tbj[kb * N_BLOCKS + b] << " 0 ";
                for (int k = 0; k < MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH; k++) {
                    int v = tb_at(k, b, kb);
                    fo << v;
                    if (v == 0) break;
                }
                fo << '\n';
            }
    }
    std::cout << "TB done: " << pairs.size() << " pairs" << std::endl;
    if (n_drop) { std::fprintf(stderr, "SHORT_DROP pairs=%ld (tb_i bit 15 set)\n", n_drop); return 4; }
    return 0;
}
