#!/bin/bash
# nws_clk NK5 (40 engines, 2026-11-30): the standard headline row + campaign (kbbal_row.sh), then KB 2500 --kb-balance
# (10 calls, 2 per CU, matching the NK4 headline's 2 calls per CU; KB 5000 balanced on 5 CUs is 1 call per CU).
# Bar: > 36,420,000 aln/s (300 MHz NK4 headline), exact, no drop flag.
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1; HB=$REPO/host/bin/host_gl_fast_evloop_kb_nb8_L256
bash $REPO/notes/nws_clk/kbbal_row.sh $B $HB; rc=$?
LOG=$REPO/logs/short4/card_$B.log
echo "== [$(date +%T)] full 200000 3 kb2500bal --kb-balance" >> $LOG
env HOST_BIN=$HB HOST_CU_TIMES=1 POWER=0 bash $REPO/scripts/run_hw_gl_ev_short.sh $B full 200000 3 tput_ev_kb2500bal --reps 11 --kb 2500 --kb-balance --inflight 8 --mode evloop --pin 2 2>&1 | tail -2 | cut -c1-500 >> $LOG
CHECK_ONLY=${B}__full_n200000_s3_tput_ev_kb2500bal bash $REPO/notes/short4/short4_card.sh $B >> $LOG 2>&1
echo NK5_CARD_DONE rc=$rc >> $LOG
