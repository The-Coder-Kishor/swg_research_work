#!/bin/bash
# Card campaign for dphls_affine_lean builds (global affine, FAST_KB + FAST_ATBWIN; notes/affine_lean/NOTES.md). Copy of
# notes/affine_diff/hw_campaign_adiff.sh with the KB host (host_galp_ovl_idle_kb_nb<NB>_L2048_lt, --kb K, K=16 default),
# a first-run 0-mismatch stop, a K=1 control, DATA_CLK read back (xbutil, read-only). affine_ref check on every run.
# Scorings admitted (ADiffScoringFits; r3+reloc mismatch > 2*open): 2/-3/-2/-1 (headline, = the 36,346 baseline) and 3/-1/-1/-1.
# Usage: notes/reloc/card_wait_then.sh bash notes/affine_lean/hw_campaign_gal.sh <build>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
H=$REPO/host/bin/host_galp_ovl_idle_kb_nb${NB}_L2048_lt; [ -x $H ] || { echo "missing host $H"; exit 3; }
RA=$REPO/scripts/run_hw_kern_lp3.sh; KB=${KB:-16}; OV="--inflight 64 --pin 2 --kb $KB"; OV1="--inflight 64 --pin 2 --kb 1"; export HOST_BIN=$H
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
clk() { echo "[clk $(date +%T)] $(ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r platform 2>/dev/null | grep -iE 'DATA_CLK|KERNEL_CLK|data clk|kernel clk'" | tr '\n' ' ')"; }
gate() {
  local j=$REPO/results/${B}__$1_n$2_s$3_$4.json
  local m=$($PY -c "import json;print(json.load(open('$j'))['mismatches'])" 2>/dev/null)
  [ "$m" = 0 ] || { echo "[campaign] STOP: first run $j missing or mismatches=$m"; echo CAMPAIGN_ABORTED; exit 5; }
}
P1="2 -3 -2 -1"; P3="3 -1 -1 -1"
step env HOST_CU_TIMES=1 PEN="$P1" $RA $B mix 10000 2 corr_kb_fev --reps 3 $OV; gate mix 10000 2 corr_kb_fev
clk
step env PEN="$P3" $RA $B mix 10000 2 corr_kb_p3 --reps 1 $OV
step env HOST_CU_TIMES=1 PEN="$P1" $RA $B affedge 1000 4 edge_kb_fev --reps 3 $OV
step env PEN="$P3" $RA $B affedge 1000 4 edge_kb_p3 --reps 1 $OV
step env HOST_CU_TIMES=1 PEN="$P1" $RA $B edge 0 32 edgeset_kb_fev --reps 1 $OV
# headline: full 20k, 9 timed passes, then 60 s sustained + power
step env HOST_CU_TIMES=1 PEN="$P1" $RA $B full 20000 3 tput_kb_fev --reps 9 $OV --idle-wait 20
clk
step env HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 PEN="$P1" $RA $B full 20000 3 pwr_kb_fev --reps 1 --duration 60 $OV --idle-wait 20
# K=1 control (same xclbin): launch-gap term
step env HOST_CU_TIMES=1 PEN="$P1" $RA $B full 20000 3 tput_kb1_fev --reps 3 $OV1
step env HOST_CU_TIMES=1 PEN="$P3" $RA $B full 20000 3 tput_kb_p3 --reps 3 $OV
clk
echo CAMPAIGN_DONE
