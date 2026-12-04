#!/bin/bash
# kbbal_card.sh (2026-11-21, Task 2): KB 5000 anomaly on the 32-engine short4 chip. Control row (stock round-robin, 5
# calls on 4 CUs) and the --kb-balance host (kb shrunk to 3125 -> 8 calls, 2 per CU). Each run checked like short4_card.sh.
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=gl_bin_pe256_nb8_nk4_L256_short4
LOG=$REPO/logs/short4/card_kbbal_$B.log; export LOG
EV="--inflight 8 --mode evloop --pin 2"
for row in "ctl:$REPO/host/bin/host_gl_fast_evloop_kb_nb8_L256:" "bal:$REPO/host/bin/host_gl_fast_evloop_kb_nb8_L256_bal:--kb-balance"; do
  IFS=: read tag hb extra <<< "$row"
  echo "== [$(date +%T)] full 200000 3 kb5000$tag $hb $extra" >> $LOG
  env HOST_BIN=$hb HOST_CU_TIMES=1 POWER=0 bash $REPO/scripts/run_hw_gl_ev_short.sh $B full 200000 3 tput_ev_kb5000$tag --reps 11 --kb 5000 $extra $EV 2>&1 | tail -2 | cut -c1-500 >> $LOG
  CHECK_ONLY=${B}__full_n200000_s3_tput_ev_kb5000$tag bash $REPO/notes/short4/short4_card.sh $B
done
echo KBBAL_DONE >> $LOG
