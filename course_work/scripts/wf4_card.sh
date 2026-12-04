#!/bin/bash
# wf4_card.sh (2026-11-11): gate-4 card runs for notes/wf4 (FAST_KB host, LONG_TILE). Usage: scripts/wf4_card.sh <build> <host_bin>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; export HOST_BIN=$2; LOG=$REPO/logs/wf4/card_$B.log
EV="--inflight 8 --mode evloop --pin 2"
for a in "full 20000 3 tput_ev_kb64 --reps ${REPS:-11} --kb 64" "mix 10000 2 corr_ev_kb64 --reps 1 --kb 64" "edge 2000 4 edge_ev_kb16 --reps 1 --kb 16"; do
  echo "== $a" >> $LOG
  POWER=${POWER:-1} bash $REPO/scripts/run_hw_gl_ev.sh $B $a $EV 2>&1 | tail -2 | cut -c1-400 >> $LOG
done
echo CARD_DONE >> $LOG
