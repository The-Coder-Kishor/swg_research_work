// [fast-tree copy: FAST_IO input beats and FAST_TBOUT>=2 output beats as dphls_fast/tb/tb_global_linear.cpp]
// File-driven C-sim testbench for DP-HLS global affine (Gotoh). Compiles against either the unmodified upstream
// tree (third_party/DP-HLS src+include, compile_configs/global_affine/design) or dphls_affine (any TB_SCHEME).
// Reads pairs ("QUERY REFERENCE" per line), runs seq_align_multiple_static in batches of N_BLOCKS,
// writes one line per pair: "<id> 0 <tb_i> <tb_j> <full> <stream-up-to-AL_END>"; stream digits are tbr_t values
// (1 INS, 2 MMI, 3 DEL, 4 NULL, 0 END). <full> = 1 if no AL_END was found within the MAXQ+MAXR buffer.
// Usage: tb <pairs.txt> <out.txt> [match mismatch open extend] [max_pairs]
// Env fallbacks (cosim cannot pass argv easily): TB_PAIRS, TB_OUT, TB_MAXPAIRS.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "params.h"
#include "seq_align_multiple.h"
#ifdef FAST_ADIFF
#include "affdiff.h"
#endif

static char_t base_to_num(char b) {
    switch (b) { case 'A': return 0; case 'C': return 1; case 'G': return 2; case 'T': return 3; default: return 0; }
}

// static: large for long sequences / many blocks
static char_t q_buf[MAX_QUERY_LENGTH][N_BLOCKS];
static char_t r_buf[MAX_REFERENCE_LENGTH][N_BLOCKS];
#ifdef FAST_IO
// [fast tree] FAST_IO: block-major bytes (block j's sequence at bytes [j*L, (j+1)*L)), 64 bytes per beat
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
// [fast tree] same byte layout as tbr_t[2L][N_B] (byte k*N_B + b), packed into 512-bit beats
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
    // defaults = upstream DP-HLS testbench/test_csim_global_affine.cpp (match 3, mismatch -1, open -1, extend -1)
    int match = argc > 6 ? atoi(argv[3]) : 3, mismatch = argc > 6 ? atoi(argv[4]) : -1;
    int open = argc > 6 ? atoi(argv[5]) : -1, extend = argc > 6 ? atoi(argv[6]) : -1;
    long max_pairs = argc > 7 ? atol(argv[7]) : (getenv("TB_MAXPAIRS") ? atol(getenv("TB_MAXPAIRS")) : -1);
    if (!pairs_path || !out_path) { std::fprintf(stderr, "usage: tb pairs out [match mismatch open extend] [max_pairs]\n"); return 2; }

#if defined(TB_RELOC) && TB_RELOC
    // [dphls_affine_reloc] admission check (host side): lemma A needs open <= 0 and extend <= 0 (8-code bin store);
    // the 6-code r3 store also needs lemma B: mismatch > 2 * open. RELOC_NOCHECK=1 skips it (necessity test only).
    {
        bool ok = open <= 0 && extend <= 0;
#if TB_SCHEME == 2
        ok = ok && (mismatch > 2 * open);
#endif
        if (!ok && !getenv("RELOC_NOCHECK")) {
            std::fprintf(stderr, "RELOC_REFUSED: scoring %d/%d/%d/%d violates the %s condition\n", match, mismatch, open,
                         extend, TB_SCHEME == 2 ? "6-code (open<=0, extend<=0, mismatch>2*open)" : "8-code (open<=0, extend<=0)");
            return 3;
        }
    }
#endif
#ifdef FAST_ADIFF
    if (!ADiffScoringFits(match, mismatch, open, extend, MAX_QUERY_LENGTH > MAX_REFERENCE_LENGTH ? MAX_QUERY_LENGTH : MAX_REFERENCE_LENGTH)) {
        std::fprintf(stderr, "FAST_ADIFF: scoring %d/%d/%d/%d not admitted (affdiff.h ADiffScoringFits)\n", match, mismatch, open, extend);
        return 3;
    }
#endif
    std::ifstream fi(pairs_path);
    std::vector<std::pair<std::string, std::string>> pairs;
    std::string q, r;
    while (fi >> q >> r) {
        if ((int)q.size() > MAX_QUERY_LENGTH || (int)r.size() > MAX_REFERENCE_LENGTH) continue;  // caller filters
        pairs.emplace_back(q, r);
        if (max_pairs > 0 && (long)pairs.size() >= max_pairs) break;
    }
    std::ofstream fo(out_path);

    static Penalties pen[FAST_KBM * N_BLOCKS];
    for (int b = 0; b < FAST_KBM * N_BLOCKS; b++) { pen[b].match = match; pen[b].mismatch = mismatch; pen[b].open = open; pen[b].extend = extend; pen[b].linear_gap = 0; }

    // [dphls_affine_lean, as dphls_swg_fast's tb_local_affine.cpp] FAST_KB: up to FAST_KB_MAX batches per kernel call
    // (fewer in the last call); otherwise one per call.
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
#else
#ifdef FAST_KB
#error "FAST_KB needs FAST_IO"
#endif
#endif
        }
#ifdef FAST_IO
#define TB_Q q_beats
#define TB_R r_beats
#else
#define TB_Q q_buf
#define TB_R r_buf
#endif
#if defined(FAST_TBOUT) && FAST_TBOUT >= 2
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, tb_beats
#ifdef FAST_KB
                                  , nkb
#endif
        );
#else
        seq_align_multiple_static(TB_Q, TB_R, ql, rl, pen, tbi, tbj, tb_streams);
#endif
        for (int kb = 0; kb < nkb; kb++)
            for (int b = 0; b < nb[kb]; b++) {
                const int x = kb * N_BLOCKS + b;
                std::string st; bool full = true;
                for (int k = 0; k < MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH; k++) {
                    int v = tb_at(k, b, kb);
                    st += char('0' + v);
                    if (v == 0) { full = false; break; }
                }
                fo << (base + x) << " 0 " << tbi[x] << ' ' << tbj[x] << ' ' << (full ? 1 : 0) << ' ' << st << '\n';
            }
    }
    std::cout << "TB done: " << pairs.size() << " pairs" << std::endl;
    return 0;
}
