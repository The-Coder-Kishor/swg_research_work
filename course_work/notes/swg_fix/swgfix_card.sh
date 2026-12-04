#!/bin/bash
# notes/swg_fix/swgfix_card.sh (2026-11-30): card campaign for a fixed-scoring SWG-short chip (dphls_swg_fix).
# Copy of notes/swg_short3/swgs3_card.sh with ONE scoring: PEN is read from builds/<B>/build_params.txt
# (-DSWG_FM/FX/FO/FE; abort if absent), the P2 / P3 rows are dropped (they would mismatch on a fixed chip), and
# HOST_BIN = host/bin/host_la_evloop_kb_swgfix_nb<NB>_L256_p<m>_<x>_<o>_<e> (that host refuses any other scoring).
# Same checks: every run exact, no drop flag, else CAMPAIGN_ABORTED.
# Usage (inside notes/reloc/card_wait_then.sh): notes/swg_fix/swgfix_card.sh <build>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
RA=$REPO/notes/swg_short/run_hw_swgs.sh; mkdir -p $REPO/logs/swg_fix; LOG=${LOG:-$REPO/logs/swg_fix/card_$B.log}
EV="--inflight 8 --mode evloop --pin 2"
BP=$REPO/builds/$B/build_params.txt
g() { grep -oE -- "-D$1=-?[0-9]+" $BP | head -1 | cut -d= -f2; }
FM=$(g SWG_FM); FX=$(g SWG_FX); FO=$(g SWG_FO); FE=$(g SWG_FE)
if ! grep -q -- "-DSWG_FIXED_SC" $BP || [ -z "$FM" ] || [ -z "$FX" ] || [ -z "$FO" ] || [ -z "$FE" ]; then
  echo "[campaign] $B: no SWG_FIXED_SC scoring in $BP" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 4; fi
P1="$FM $FX $FO $FE"
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
export HOST_BIN=${HOST_BIN:-$REPO/host/bin/host_la_evloop_kb_swgfix_nb${NB}_L256_p${FM}_${FX}_${FO}_${FE}}
[ -x $HOST_BIN ] || { echo "[campaign] host $HOST_BIN missing (notes/swg_fix/build_host_swgfix.sh $NB 256 $P1)" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 4; }
echo "[campaign] $B fixed scoring $P1 host $HOST_BIN" >> $LOG
check() { local R=$REPO/results/$1
  local m=$($PY -c "import json;print(json.load(open('$R.json'))['mismatches'])" 2>/dev/null)
  local nd=0; [ -f $R.kernel.txt ] && nd=$(awk '$3 < 0' $R.kernel.txt | wc -l)
  [ -f $R.kernel.txt.gz ] && nd=$((nd + $(zcat $R.kernel.txt.gz | awk '$3 < 0' | wc -l)))
  if [ "$nd" != 0 ]; then echo "[campaign] SWGS_DROP_FLAG: $nd pairs with tb_i bit 15 in $1" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 6; fi
  if [ "$m" != 0 ]; then echo "[campaign] STOP: $1 mismatches=$m" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 5; fi
  echo "[check] $1 exact, no drop flag" >> $LOG; }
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
clk
echo "== [$(date +%T)] power" >> $LOG
env PEN="$P1" POWER=1 IDLE_PRE=10 HOST_CU_TIMES=1 bash $RA $B full 200000 3 pwr_kb256 --duration 20 --kb 256 $EV --idle-wait 10 2>&1 | tail -2 | cut -c1-500 >> $LOG
echo CARD_DONE >> $LOG
