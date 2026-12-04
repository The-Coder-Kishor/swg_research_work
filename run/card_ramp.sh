#!/bin/bash
# Ordered, guarded card session (login node): vadd board check -> known-good v4_qx -> v4_qx hbp at 250 / 275 / 300 MHz.
# Every card run has run/card_guard.sh beside it (via card_remote.sh). Stops at the first failure, guard trip,
# firewall trip, or when the last peak power leaves less than STEP_W of headroom below PMAX.
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); cd $REPO
PMAX=${PMAX:-66}; STEP_W=${STEP_W:-6}; LOG=logs/card_ramp.log
fw() { ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; xbutil examine -d 0000:02:00.1 -r firewall 2>&1 | grep Level'" 2>&1 | grep -vE "job control|process group"; }
echo "== $(date -Is) vadd" | tee -a $LOG
bash tools/vadd/run.sh 2>&1 | tee -a $LOG | grep -q "PASS" || { echo "STOP: vadd failed" | tee -a $LOG; exit 1; }
for N in swg_v4_qx_pe256_nb4_nk4_L256 swg_v4_qx_pe256_nb4_nk4_L256_hbp_clk250 swg_v4_qx_pe256_nb4_nk4_L256_hbp_clk275 swg_v4_qx_pe256_nb4_nk4_L256_hbp; do
  R=results/card/$N; [ -f $R/card.log ] && mv $R/card.log $R/card_prev_$(date +%m%d%H%M).log
  echo "== $(date -Is) $N" | tee -a $LOG
  bash run/card_run.sh $N 2>&1 | grep -E "EXACT|FAIL|guard|GUARD|what|CARD_" | tee -a $LOG
  F=$(fw); echo "firewall: $F" | tee -a $LOG
  grep -q "GUARD_TRIP" $R/power_guard.csv 2>/dev/null && { echo "STOP: guard tripped" | tee -a $LOG; exit 2; }
  grep -q "^tput .*EXACT" $R/card.log || { echo "STOP: $N did not finish exact" | tee -a $LOG; exit 3; }
  echo "$F" | grep -q "GOOD" || { echo "STOP: firewall" | tee -a $LOG; exit 4; }
  PK=$(awk 'NR>1 && $2+0>p {p=$2} END{print p+0}' $R/power_guard.csv)
  awk -v p=$PK -v m=$PMAX -v s=$STEP_W 'BEGIN{exit !(p > m - s)}' && { echo "STOP: peak $PK W leaves < $STEP_W W headroom" | tee -a $LOG; exit 5; }
done
echo "RAMP_DONE" | tee -a $LOG
