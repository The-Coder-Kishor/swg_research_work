#!/bin/bash
# Card campaign for dphls_swg_fast builds (FAST_KB + FAST_ATBWIN; notes/swg_fast/NOTES.md). Copy of
# notes/swg_diff/hw_campaign_swg.sh with the KB host (host_galp_ovl_idle_kb_nb<NB>_L2048_lt, --kb K), K=16 default,
# a K=1 control (launch-gap term), 2/-3/-2/-2 headline for bin too, and DATA_CLK read back (xbutil, read-only).
# Safety: the first run (mix 10k) must produce a JSON with 0 mismatches, else the campaign stops.
# Usage: notes/reloc/card_wait_then.sh bash notes/swg_fast/hw_campaign_swgf.sh <build>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
H=$REPO/host/bin/host_galp_ovl_idle_kb_nb${NB}_L2048_lt; [ -x $H ] || { echo "missing host $H"; exit 3; }
RA=$REPO/scripts/run_hw_la_ev.sh; KB=${KB:-16}; OV="--inflight 64 --pin 2 --kb $KB"; OV1="--inflight 64 --pin 2 --kb 1"; export HOST_BIN=$H
RELOC_R3=0; case $B in la_r3_*reloc*) RELOC_R3=1;; esac
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
clk() { echo "[clk $(date +%T)] $(ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r platform 2>/dev/null | grep -iE 'DATA_CLK|KERNEL_CLK|data clk|kernel clk'" | tr '\n' ' ')"; }
trimchk() {  # kind n seed tag pen
  local f=$REPO/results/${B}__$1_n$2_s$3_$4.kernel.txt.gz
  local c=$REPO/data/cache/la_$1_n$2_L2048_s$3_pe128_p$(echo $5 | tr ' ' '_')
  [ -f $f ] && echo "[trim] $1 $5: $($PY $REPO/notes/swg_diff/swg_trim_check.py $c/pairs.txt $f --pen "$5")"
}
gate() {
  local j=$REPO/results/${B}__$1_n$2_s$3_$4.json
  local m=$($PY -c "import json;print(json.load(open('$j'))['mismatches'])" 2>/dev/null)
  [ "$m" = 0 ] || { echo "[campaign] STOP: first run $j missing or mismatches=$m"; echo CAMPAIGN_ABORTED; exit 5; }
}
P1="2 -3 -2 -1"; P2="2 -3 -2 -2"; P3="3 -1 -1 -1"
if [ $RELOC_R3 = 0 ]; then PH="$P1"; SX=kb_fev; else PH="$P2"; SX=kb_p2322_fev; fi
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$PH" $RA $B mix 10000 2 corr_$SX --reps 3 $OV; gate mix 10000 2 corr_$SX; trimchk mix 10000 2 corr_$SX "$PH"
clk
step env KEEP_KERNEL=1 PEN="$PH" $RA $B sw 2000 5 sw_$SX --reps 1 $OV; trimchk sw 2000 5 sw_$SX "$PH"
step env KEEP_KERNEL=1 PEN="$PH" $RA $B adv 2000 7 adv_$SX --reps 1 $OV; trimchk adv 2000 7 adv_$SX "$PH"
step env PEN="$PH" $RA $B affedge 1000 4 affedge_$SX --reps 1 $OV
step env PEN="$PH" $RA $B edge 0 32 edge_$SX --reps 1 $OV
# headline: full 20k, 9 timed passes, then 60 s sustained + power
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$PH" $RA $B full 20000 3 tput_$SX --reps 9 $OV --idle-wait 20; trimchk full 20000 3 tput_$SX "$PH"
clk
step env PEN="$PH" REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_${SX}.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 \
  $RA $B full 20000 3 pwr_$SX --reps 1 --duration 60 $OV --idle-wait 20
# K=1 control (same xclbin): launch-gap term
step env PEN="$PH" REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_${SX}.kernel.txt.gz HOST_CU_TIMES=1 $RA $B full 20000 3 tput_${SX}_k1 --reps 3 $OV1
if [ $RELOC_R3 = 0 ]; then  # bin: also the 2/-3/-2/-2 headline (compare 34,708 bin / 36,836 r3)
  step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$P2" $RA $B full 20000 3 tput_kb_p2322_fev --reps 5 $OV; trimchk full 20000 3 tput_kb_p2322_fev "$P2"
else  # r3+reloc: 2/-3/-2/-2 is the only headline; mix at it already covered
  :
fi
clk
step env KEEP_KERNEL=1 PEN="$P3" $RA $B mix 10000 2 corr_kb_p3_fev --reps 1 $OV; trimchk mix 10000 2 corr_kb_p3_fev "$P3"
step env KEEP_KERNEL=1 PEN="$P3" $RA $B sw 2000 5 sw_kb_p3_fev --reps 1 $OV; trimchk sw 2000 5 sw_kb_p3_fev "$P3"
step env KEEP_KERNEL=1 PEN="$P3" $RA $B adv 2000 7 adv_kb_p3_fev --reps 1 $OV; trimchk adv 2000 7 adv_kb_p3_fev "$P3"
step env PEN="$P3" $RA $B affedge 1000 4 affedge_kb_p3_fev --reps 1 $OV
step env KEEP_KERNEL=1 PEN="$P3" $RA $B full 20000 3 tput_kb_p3_fev --reps 3 $OV; trimchk full 20000 3 tput_kb_p3_fev "$P3"
echo CAMPAIGN_DONE
