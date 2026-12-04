#!/bin/bash
# notes/swg_lfix: card campaign for a FIXED-scoring SWG-long build (dphls_swg_ms_fix, -DSWG_FIXED_SC). Copy of
# notes/swg_fast/hw_campaign_swgf.sh that runs ONLY the compiled scoring (read from builds/<B>/build_params.txt:
# -DSWG_FM/FX/FO/FE) on the fixed host host/bin/host_galp_ovl_idle_kb_lfix_nb<NB>_L2048_p<m>_<x>_<o>_<e> (it refuses any
# other scoring). Sets as the run-time campaign: corr mix 10k (gate: 0 mismatches or stop), sw, adv, affedge, edge,
# headline full 20k x 9 passes, 60 s sustained + power, K=1 control. Bin builds only.
# Usage: notes/reloc/card_wait_then.sh bash notes/swg_lfix/lfix_campaign.sh <build>   (or notes/swg_lfix/card_run.sh <build>)
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
BP=$REPO/builds/$B/build_params.txt
grep -q -- "-DSWG_FIXED_SC" $BP || { echo "not a fixed-scoring build: $BP"; exit 3; }
FM=$(grep -o -- "-DSWG_FM=[-0-9]*" $BP | head -1 | cut -d= -f2); FX=$(grep -o -- "-DSWG_FX=[-0-9]*" $BP | head -1 | cut -d= -f2)
FO=$(grep -o -- "-DSWG_FO=[-0-9]*" $BP | head -1 | cut -d= -f2); FE=$(grep -o -- "-DSWG_FE=[-0-9]*" $BP | head -1 | cut -d= -f2)
[ -n "$FE" ] || { echo "no SWG_FM/FX/FO/FE in $BP"; exit 3; }
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/'); PE=$(echo $B | sed -E 's/.*_pe([0-9]+)_.*/\1/')
H=$REPO/host/bin/host_galp_ovl_idle_kb_lfix_nb${NB}_L2048_p${FM}_${FX}_${FO}_${FE}; [ -x $H ] || { echo "missing host $H (notes/swg_lfix/build_host_lfix.sh $NB 2048 $FM $FX $FO $FE)"; exit 3; }
RA=$REPO/scripts/run_hw_la_ev.sh; KB=${KB:-16}; OV="--inflight 64 --pin 2 --kb $KB"; OV1="--inflight 64 --pin 2 --kb 1"; export HOST_BIN=$H
case $B in la_r3_*) echo "r3 build: not supported by this campaign"; exit 3;; esac
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
clk() { echo "[clk $(date +%T)] $(ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r platform 2>/dev/null | grep -iE 'DATA_CLK|KERNEL_CLK|data clk|kernel clk'" | tr '\n' ' ')"; }
trimchk() {  # kind n seed tag pen
  local f=$REPO/results/${B}__$1_n$2_s$3_$4.kernel.txt.gz
  local c=$REPO/data/cache/la_$1_n$2_L2048_s$3_pe${PE}_p$(echo $5 | tr ' ' '_')
  [ -f $f ] && echo "[trim] $1 $5: $($PY $REPO/notes/swg_diff/swg_trim_check.py $c/pairs.txt $f --pen "$5")"
}
gate() {
  local j=$REPO/results/${B}__$1_n$2_s$3_$4.json
  local m=$($PY -c "import json;print(json.load(open('$j'))['mismatches'])" 2>/dev/null)
  [ "$m" = 0 ] || { echo "[campaign] STOP: first run $j missing or mismatches=$m"; echo CAMPAIGN_ABORTED; exit 5; }
}
PH="$FM $FX $FO $FE"; SX=kb_lfix_p${FM}_${FX}_${FO}_${FE}
echo "[campaign] fixed scoring $PH, host $H"
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$PH" $RA $B mix 10000 2 corr_$SX --reps 3 $OV; gate mix 10000 2 corr_$SX; trimchk mix 10000 2 corr_$SX "$PH"
clk
step env KEEP_KERNEL=1 PEN="$PH" $RA $B sw 2000 5 sw_$SX --reps 1 $OV; trimchk sw 2000 5 sw_$SX "$PH"
step env KEEP_KERNEL=1 PEN="$PH" $RA $B adv 2000 7 adv_$SX --reps 1 $OV; trimchk adv 2000 7 adv_$SX "$PH"
step env PEN="$PH" $RA $B affedge 1000 4 affedge_$SX --reps 1 $OV
step env PEN="$PH" $RA $B edge 0 32 edge_$SX --reps 1 $OV
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$PH" $RA $B full 20000 3 tput_$SX --reps 9 $OV --idle-wait 20; trimchk full 20000 3 tput_$SX "$PH"
clk
step env PEN="$PH" REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_${SX}.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 \
  $RA $B full 20000 3 pwr_$SX --reps 1 --duration 60 $OV --idle-wait 20
step env PEN="$PH" REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_${SX}.kernel.txt.gz HOST_CU_TIMES=1 $RA $B full 20000 3 tput_${SX}_k1 --reps 3 $OV1
echo CAMPAIGN_DONE
