#!/bin/bash
# notes/short150 copy of notes/swg_short3/swgs3_card.sh (150-bp datasets via run_hw_swgs_150.sh; host default host_la_evloop_kb_swgs_nb<NB>_L<L> = L192).
# Card campaign for swg_short3 chips (free-running fill; notes/swg_short3/NOTES.md). Same rows as
# notes/swg_short/swgs_card.sh (which stays untouched for chip 129553 / card 129554), with two changes:
#  - EVERY run is checked (not only the first): any mismatches != 0 stops the campaign (CAMPAIGN_ABORTED);
#  - the fill's sticky drop flag (tb_i bit 15, i.e. a negative tb_i in the host output) is detected explicitly: on a
#    mismatching run run_hw_swgs.sh keeps results/<B>__<run>.kernel.txt, and any line with tb_i < 0 prints
#    "SWGS_DROP_FLAG" and stops the campaign.
# Usage (inside card_wait_then.sh): notes/swg_short3/swgs3_card.sh <build>   (host as run_hw_swgs.sh: HOST_BIN overrides)
# Test hook: CHECK_ONLY=<results prefix> runs only the check on existing results/<prefix>.json (+ .kernel.txt).
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
RA=$REPO/notes/short150/run_hw_swgs_150.sh; mkdir -p $REPO/logs/short150; LOG=${LOG:-$REPO/logs/short150/card_$B.log}
EV="--inflight 8 --mode evloop --pin 2"
P1="2 -3 -2 -1"; P2="2 -3 -2 -2"; P3="3 -1 -1 -1"
# check <results prefix>: 0 = exact and no drop flag; else logs the reason and exits the campaign
check() { local R=$REPO/results/$1
  local m=$($PY -c "import json;print(json.load(open('$R.json'))['mismatches'])" 2>/dev/null)
  local nd=0; [ -f $R.kernel.txt ] && nd=$(awk '$3 < 0' $R.kernel.txt | wc -l)
  [ -f $R.kernel.txt.gz ] && nd=$((nd + $(zcat $R.kernel.txt.gz | awk '$3 < 0' | wc -l)))
  if [ "$nd" != 0 ]; then echo "[campaign] SWGS_DROP_FLAG: $nd pairs with tb_i bit 15 in $1" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 6; fi
  if [ "$m" != 0 ]; then echo "[campaign] STOP: $1 mismatches=$m" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 5; fi
  echo "[check] $1 exact, no drop flag" >> $LOG; }
if [ -n "${CHECK_ONLY:-}" ]; then check $CHECK_ONLY; exit 0; fi
run() { local pen=$1; local kind=$2 n=$3 seed=$4 tag=$5; shift; echo "== [$(date +%T)] PEN=$pen $*" >> $LOG
  env PEN="$pen" HOST_CU_TIMES=1 bash $RA $B "$@" $EV 2>&1 | tail -2 | cut -c1-500 >> $LOG
  check ${B}__${kind}_n${n}_s${seed}_${tag}; }
clk() { echo "[clk $(date +%T)] $(ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r platform 2>/dev/null | grep -iE 'DATA_CLK|KERNEL_CLK|data clk|kernel clk'" | tr '\n' ' ')" >> $LOG; }
run "$P1" mix 10000 2 corr_kb64 --reps 1 --kb 64
clk
run "$P1" full 200000 3 tput_kb256 --reps ${REPS:-11} --kb 256
run "$P1" edge 0 32 edge_kb4 --reps 1 --kb 4
run "$P1" sw 5000 5 sw_kb64 --reps 1 --kb 64
run "$P1" adv 5000 7 adv_kb64 --reps 1 --kb 64
run "$P1" affedge 2000 4 affedge_kb16 --reps 1 --kb 16
run "$P1" pbsim 5000 7 pbsim_kb64 --reps 1 --kb 64
run "$P1" mix 20000 5 corr_kb250 --reps 1 --kb 250
run "$P1" mix 3001 9 corr_kb3 --reps 1 --kb 3
run "$P1" full 200000 3 tput_kb1250 --reps ${REPS:-11} --kb 1250
run "$P1" full 240000 3 tput_kb1250b --reps ${REPS:-11} --kb 1250  # short150: 96 calls = 16 per CU at NK6 (balanced)
run "$P2" mix 10000 2 corr_p2_kb64 --reps 1 --kb 64
run "$P2" adv 5000 7 adv_p2_kb64 --reps 1 --kb 64
run "$P2" full 200000 3 tput_p2_kb256 --reps ${REPS:-11} --kb 256
run "$P3" mix 10000 2 corr_p3_kb64 --reps 1 --kb 64
run "$P3" adv 5000 7 adv_p3_kb64 --reps 1 --kb 64
run "$P3" full 20000 3 tput_p3_kb256 --reps 3 --kb 256
clk
echo "== [$(date +%T)] power" >> $LOG
env PEN="$P1" POWER=1 IDLE_PRE=10 HOST_CU_TIMES=1 bash $RA $B full 200000 3 pwr_kb256 --duration 20 --kb 256 $EV --idle-wait 10 2>&1 | tail -2 | cut -c1-500 >> $LOG
echo CARD_DONE >> $LOG
