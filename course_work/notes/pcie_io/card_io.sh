#!/bin/bash
# notes/pcie_io: card rows for the packed-I/O chip (dphls_short4_io, host pk11). Run inside notes/reloc/card_wait_then.sh.
# Usage: card_io.sh [build]   (default gl_bin_pe256_nb8_nk4_L256_short4io)
# Rows: headline full 200k s3 KB 5000 --kb-balance (kernel bar >= 36.42M exact; serial / overlapped / conv e2e), KB 1250 and
# 250 balanced (e2e vs call size), then correctness rows mix 10k s2 KB 64 and edge 2000 s4 KB 16 (oracle exact).
R=/home/aditya.shankar/genomic_ternary_packing_idea; B=${1:-gl_bin_pe256_nb8_nk4_L256_short4io}; H=$R/host/bin/host_gl_io_evloop_nb8_L256_pk11
LOG=$R/logs/pcie_io/card_${B}_pk11.log
bash $R/notes/pcie_io/card_measure.sh $B $H pk11 "5000 1250 250"
for a in "mix 10000 2 io_pk11_corr_kb64 --reps 1 --pipe-reps 2 --kb 64" "edge 2000 4 io_pk11_edge_kb16 --reps 1 --pipe-reps 2 --kb 16"; do
  echo "== [$(date +%T)] $a" >> $LOG
  env HOST_BIN=$H POWER=0 bash $R/scripts/run_hw_gl_ev_short.sh $B $a --inflight 8 --mode evloop --pin 2 --conv-threads 4 2>&1 | tail -2 | cut -c1-400 >> $LOG
done
echo CARD_DONE >> $LOG
