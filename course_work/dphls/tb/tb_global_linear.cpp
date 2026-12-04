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

static char_t base_to_num(char b) {
    switch (b) { case 'A': return 0; case 'C': return 1; case 'G': return 2; case 'T': return 3; default: return 0; }
}

// static: large for long sequences / many blocks
static char_t q_buf[MAX_QUERY_LENGTH][N_BLOCKS];
static char_t r_buf[MAX_REFERENCE_LENGTH][N_BLOCKS];
static tbr_t tb_streams[MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH][N_BLOCKS];

int main(int argc, char **argv) {
    const char *pairs_path = argc > 1 ? argv[1] : getenv("TB_PAIRS");
    const char *out_path = argc > 2 ? argv[2] : getenv("TB_OUT");
    int match = argc > 5 ? atoi(argv[3]) : 2, mismatch = argc > 5 ? atoi(argv[4]) : -3, gap = argc > 5 ? atoi(argv[5]) : -1;
    long max_pairs = argc > 6 ? atol(argv[6]) : (getenv("TB_MAXPAIRS") ? atol(getenv("TB_MAXPAIRS")) : -1);
    if (!pairs_path || !out_path) { std::fprintf(stderr, "usage: tb pairs out [match mismatch gap] [max_pairs]\n"); return 2; }

    std::ifstream fi(pairs_path);
    std::vector<std::pair<std::string, std::string>> pairs;
    std::string q, r;
    while (fi >> q >> r) {
        if ((int)q.size() > MAX_QUERY_LENGTH || (int)r.size() > MAX_REFERENCE_LENGTH) continue;  // caller filters
        pairs.emplace_back(q, r);
        if (max_pairs > 0 && (long)pairs.size() >= max_pairs) break;
    }
    std::ofstream fo(out_path);

    Penalties pen[N_BLOCKS];
    for (int b = 0; b < N_BLOCKS; b++) { pen[b].match = match; pen[b].mismatch = mismatch; pen[b].linear_gap = gap; }

    for (size_t base = 0; base < pairs.size(); base += N_BLOCKS) {
        idx_t ql[N_BLOCKS], rl[N_BLOCKS], tbi[N_BLOCKS], tbj[N_BLOCKS];
        int nb = 0;
        for (int b = 0; b < N_BLOCKS; b++) {
            // pad an incomplete last batch by repeating pair 0 of the batch (output ignored)
            const auto &p = pairs[base + b < pairs.size() ? base + b : base];
            if (base + b < pairs.size()) nb++;
            ql[b] = p.first.size(); rl[b] = p.second.size();
            for (int i = 0; i < MAX_QUERY_LENGTH; i++) q_buf[i][b] = i < (int)p.first.size() ? base_to_num(p.first[i]) : char_t(0);
            for (int i = 0; i < MAX_REFERENCE_LENGTH; i++) r_buf[i][b] = i < (int)p.second.size() ? base_to_num(p.second[i]) : char_t(0);
        }
        seq_align_multiple_static(q_buf, r_buf, ql, rl, pen, tbi, tbj, tb_streams);
        for (int b = 0; b < nb; b++) {
            fo << (base + b) << " 0 " << tbi[b] << ' ' << tbj[b] << " 0 ";
            for (int k = 0; k < MAX_REFERENCE_LENGTH + MAX_QUERY_LENGTH; k++) {
                int v = tb_streams[k][b].to_int();
                fo << v;
                if (v == 0) break;
            }
            fo << '\n';
        }
    }
    std::cout << "TB done: " << pairs.size() << " pairs" << std::endl;
    return 0;
}
