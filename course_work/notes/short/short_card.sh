#!/bin/bash
# Card runs for the short-tile chip (KB host nb8 L256). Usage: notes/short/short_card.sh <build> <host_bin>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; export HOST_BIN=$2; mkdir -p $REPO/logs/short; LOG=$REPO/logs/short/card_$B.log
EV="--inflight 8 --mode evloop --pin 2"
for a in "full 100000 3 tput_ev_kb64 --reps ${REPS:-11} --kb 64" "full 200000 3 tput_ev_kb256 --reps ${REPS:-11} --kb 256" "mix 10000 2 corr_ev_kb64 --reps 1 --kb 64" "edge 2000 4 edge_ev_kb16 --reps 1 --kb 16" "full 200000 3 pwr_ev_kb256 --duration 20 --kb 256"; do
  echo "== $a" >> $LOG
  POWER=${POWER:-1} bash $REPO/scripts/run_hw_gl_ev_short.sh $B $a $EV 2>&1 | tail -2 | cut -c1-400 >> $LOG
done
echo CARD_DONE >> $LOG
