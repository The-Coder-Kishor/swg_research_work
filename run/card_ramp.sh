#!/bin/bash
# Guarded card session after the U50 shutdown (login node): vadd board check, then sustained power vs clock at
# clocks below anything that has failed (tools/power_sweep.sh) for v4_qx and v4_qc (same XO as the two builds that
# failed). Full-clock runs are decided from these numbers, by hand.
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); cd $REPO; LOG=logs/card_ramp.log
echo "== $(date -Is) vadd" | tee -a $LOG
bash tools/vadd/run.sh 2>&1 | tee -a $LOG | grep -q "PASS" || { echo "STOP: vadd failed" | tee -a $LOG; exit 1; }
[ "${RAMP_SWEEP:-0}" = 1 ] || { echo "PAUSED after vadd (set RAMP_SWEEP=1 to continue with the power sweeps)" | tee -a $LOG; exit 0; }
echo "== $(date -Is) power sweep v4_qx" | tee -a $LOG
bash tools/power_sweep.sh swg_v4_qx_pe256_nb4_nk4_L256 "150 200 230 250" 5 2>&1 | tee -a $LOG; [ ${PIPESTATUS[0]} = 0 ] || exit 2
echo "== $(date -Is) power sweep v4_qc" | tee -a $LOG
bash tools/power_sweep.sh swg_v4_qc_pe256_nb4_nk4_L256_v251u "200 230 250" 5 2>&1 | tee -a $LOG; [ ${PIPESTATUS[0]} = 0 ] || exit 3
echo "RAMP_DONE" | tee -a $LOG
