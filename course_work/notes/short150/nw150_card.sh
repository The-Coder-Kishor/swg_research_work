#!/bin/bash
# notes/short150 copy of notes/short4/short4_card.sh (150-bp datasets via run_hw_gl_ev_150.sh, L192 host, --kb-balance).
# Card campaign for NW-short round 4 chips (free-running fill / walker; notes/short4/NOTES.md). Rows as notes/short/short_card.sh
# + notes/short2 KB rows, with the swg_short3 checks: EVERY run is checked; any mismatches != 0 stops the campaign
# (CAMPAIGN_ABORTED), and the fill's sticky drop flag (tb_i bit 15 = a negative tb_i in the kept kernel.txt of a
# mismatching run) prints SHORT_DROP_FLAG and stops it.
# Test hook: CHECK_ONLY=<prefix> [RESDIR=<dir>] [LOG=<file>] runs only check() on <dir>/<prefix>.json (+ .kernel.txt).
# Usage (inside card_wait_then.sh): notes/short4/short4_card.sh <build> [host_bin]   (default host: the round-1 KB host)
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
export HOST_BIN=${2:-$REPO/host/bin/host_gl_fast_evloop_kb_nb8_L192}
PY=$HOME/programs/miniconda/bin/python3
RA=$REPO/notes/short150/run_hw_gl_ev_150.sh; mkdir -p $REPO/logs/short150; LOG=${LOG:-$REPO/logs/short150/card_$B.log}
EV="--inflight 8 --mode evloop --pin 2 --kb-balance"  # short150: NK6 -> calls balanced over CUs
check() { local R=${RESDIR:-$REPO/results}/$1
  local m=$($PY -c "import json;print(json.load(open('$R.json'))['mismatches'])" 2>/dev/null)
  local nd=0; [ -f $R.kernel.txt ] && nd=$(awk '$3 < 0' $R.kernel.txt | wc -l)
  if [ "$nd" != 0 ]; then echo "[campaign] SHORT_DROP_FLAG: $nd pairs with tb_i bit 15 in $1" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 6; fi
  if [ "$m" != 0 ]; then echo "[campaign] STOP: $1 mismatches=$m" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 5; fi
  echo "[check] $1 exact, no drop flag" >> $LOG; }
if [ -n "${CHECK_ONLY:-}" ]; then check $CHECK_ONLY; exit 0; fi  # test hook: check existing ${RESDIR:-results}/<prefix>.json (+ .kernel.txt)
run() { local kind=$1 n=$2 seed=$3 tag=$4; echo "== [$(date +%T)] $*" >> $LOG
  env HOST_CU_TIMES=1 POWER=0 bash $RA $B "$@" $EV 2>&1 | tail -2 | cut -c1-500 >> $LOG
  check ${B}__${kind}_n${n}_s${seed}_${tag}; }
clk() { echo "[clk $(date +%T)] $(ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r platform 2>/dev/null | grep -iE 'DATA_CLK|KERNEL_CLK|data clk|kernel clk'" | tr '\n' ' ')" >> $LOG; }
run mix 10000 2 corr_ev_kb64 --reps 1 --kb 64
clk
run full 200000 3 tput_ev_kb256 --reps ${REPS:-11} --kb 256
run full 200000 3 tput_ev_kb5000 --reps ${REPS:-11} --kb 5000
run edge 2000 4 edge_ev_kb16 --reps 1 --kb 16
run mix 3001 9 corr_ev_kb3 --reps 1 --kb 3
run full 100000 3 tput_ev_kb64 --reps ${REPS:-11} --kb 64
run mix 20000 5 corr_ev_kb250 --reps 1 --kb 250
run full 200000 3 tput_ev_kb1250 --reps ${REPS:-11} --kb 1250
clk
echo "== [$(date +%T)] power" >> $LOG
env HOST_CU_TIMES=1 POWER=1 bash $RA $B full 200000 3 pwr_ev_kb256 --duration 20 --kb 256 $EV 2>&1 | tail -2 | cut -c1-500 >> $LOG
echo CARD_DONE >> $LOG
