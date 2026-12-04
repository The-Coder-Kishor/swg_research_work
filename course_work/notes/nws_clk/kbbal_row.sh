#!/bin/bash
# nws_clk: the headline row for a 32-engine NW-short chip (copy of notes/short4/fp/kbbal_card.sh with the build as an
# argument): full 200k s3, KB 5000 with --kb-balance (8 calls, 2 per CU), 11 reps, checked like short4_card.sh
# (exact + no drop flag), then the standard short4 campaign. Bar: > 30,495,866 aln/s (short4 NK4, same row), exact.
# Usage (inside card_wait_then.sh): notes/nws_clk/kbbal_row.sh <build> [host_bin]
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
HB=${2:-$REPO/host/bin/host_gl_fast_evloop_kb_nb8_L256}
LOG=$REPO/logs/short4/card_$B.log; export LOG; mkdir -p $REPO/logs/short4
EV="--inflight 8 --mode evloop --pin 2"
echo "== [$(date +%T)] full 200000 3 kb5000bal $HB --kb-balance" >> $LOG
env HOST_BIN=$HB HOST_CU_TIMES=1 POWER=0 bash $REPO/scripts/run_hw_gl_ev_short.sh $B full 200000 3 tput_ev_kb5000bal --reps 11 --kb 5000 --kb-balance $EV 2>&1 | tail -2 | cut -c1-500 >> $LOG
CHECK_ONLY=${B}__full_n200000_s3_tput_ev_kb5000bal bash $REPO/notes/short4/short4_card.sh $B || exit $?
bash $REPO/notes/short4/short4_card.sh $B $HB
