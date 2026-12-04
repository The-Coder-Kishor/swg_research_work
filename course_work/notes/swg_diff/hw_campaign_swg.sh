#!/bin/bash
# Card campaign for dphls_swg_diff builds (local affine / SWG on the difference PE; notes/swg_diff/NOTES.md).
# Runner: scripts/run_hw_la_ev.sh (swg_ref oracle, same data caches as the old local-affine campaign
# notes/local_affine/la_campaign.sh) with HOST_BIN = the affine FAST_IO event-loop host (block-major for NB > 1, as
# notes/affine_diff/hw_campaign_adiff.sh): host interface and output line are the same for local and global affine.
# After each kept kernel output: host SWG trim check (notes/swg_diff/swg_trim_check.py --pen) vs an independent Gotoh.
# Scorings: r3 + TB_RELOC builds only run scorings with mismatch > 2*extend (gate 0b: lemma B in local); their
# exact-SWG headline scoring is 2/-3/-2/-2 (mismatch > 2*extend AND match+open+extend <= 0). The host has no
# FAST_ADIFF admission check (SWGDiffScoringFits / SWGDiffRelocR3Fits must be called by a production host).
# Safety: the first run (mix 10k) must produce a JSON with 0 mismatches, else the campaign stops (untested
# host/kernel pairing on a shared card).
# Usage: notes/reloc/card_wait_then.sh bash notes/swg_diff/hw_campaign_swg.sh <build>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
if [ $NB = 1 ]; then H=$REPO/host/bin/host_galp_ovl_idle_nb1_L2048_lt
else H=$REPO/host/bin/host_galp_ovl_idle_bm_nb${NB}_L2048_lt; [ -x $H ] || bash $REPO/scripts/build_host_kern_lp_overlap_idle_bm.sh $NB 2048 || exit 3; fi
RA=$REPO/scripts/run_hw_la_ev.sh; OV="--inflight 64 --pin 2"; export HOST_BIN=$H
RELOC_R3=0; case $B in la_r3_*reloc*) RELOC_R3=1;; esac
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
trimchk() {  # kind n seed tag pen
  local f=$REPO/results/${B}__$1_n$2_s$3_$4.kernel.txt.gz
  local c=$REPO/data/cache/la_$1_n$2_L2048_s$3_pe128_p$(echo $5 | tr ' ' '_')
  [ -f $f ] && echo "[trim] $1 $5: $($PY $REPO/notes/swg_diff/swg_trim_check.py $c/pairs.txt $f --pen "$5")"
}
gate() {  # stop unless results/<B>__<kind>_n<n>_s<seed>_<tag>.json exists with mismatches == 0
  local j=$REPO/results/${B}__$1_n$2_s$3_$4.json
  local m=$($PY -c "import json;print(json.load(open('$j'))['mismatches'])" 2>/dev/null)
  [ "$m" = 0 ] || { echo "[campaign] STOP: first run $j missing or mismatches=$m"; echo CAMPAIGN_ABORTED; exit 5; }
}
P1="2 -3 -2 -1"; P2="2 -3 -2 -2"; P3="3 -1 -1 -1"
if [ $RELOC_R3 = 0 ]; then PH="$P1"; TH=tput_fev; else PH="$P2"; TH=tput_p2322_fev; fi
CT=$([ $RELOC_R3 = 0 ] && echo corr_fev || echo corr_p2322_fev)
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$PH" $RA $B mix 10000 2 $CT --reps 3 $OV; gate mix 10000 2 $CT; trimchk mix 10000 2 $CT "$PH"
SX=$([ $RELOC_R3 = 0 ] && echo fev || echo p2322_fev)
step env KEEP_KERNEL=1 PEN="$PH" $RA $B sw 2000 5 sw_$SX --reps 1 $OV; trimchk sw 2000 5 sw_$SX "$PH"
step env KEEP_KERNEL=1 PEN="$PH" $RA $B adv 2000 7 adv_$SX --reps 1 $OV; trimchk adv 2000 7 adv_$SX "$PH"
step env PEN="$PH" $RA $B affedge 1000 4 affedge_$SX --reps 1 $OV
step env PEN="$PH" $RA $B edge 0 32 edge_$SX --reps 1 $OV
step env KEEP_KERNEL=1 PEN="$P3" $RA $B mix 10000 2 corr_p3_fev --reps 1 $OV; trimchk mix 10000 2 corr_p3_fev "$P3"
step env KEEP_KERNEL=1 PEN="$P3" $RA $B sw 2000 5 sw_p3_fev --reps 1 $OV; trimchk sw 2000 5 sw_p3_fev "$P3"
step env KEEP_KERNEL=1 PEN="$P3" $RA $B adv 2000 7 adv_p3_fev --reps 1 $OV; trimchk adv 2000 7 adv_p3_fev "$P3"
step env PEN="$P3" $RA $B affedge 1000 4 affedge_p3_fev --reps 1 $OV
# headline: full 20k (2/-3/-2/-1; r3+reloc: 2/-3/-2/-2), 9 timed passes, then 60 s sustained + power
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 PEN="$PH" $RA $B full 20000 3 $TH --reps 9 $OV --idle-wait 20; trimchk full 20000 3 $TH "$PH"
step env PEN="$PH" REF_KERNEL=$REPO/results/${B}__full_n20000_s3_${TH}.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 \
  $RA $B full 20000 3 pwr_${TH#tput_} --reps 1 --duration 60 $OV --idle-wait 20
step env KEEP_KERNEL=1 PEN="$P3" $RA $B full 20000 3 tput_p3_fev --reps 3 $OV; trimchk full 20000 3 tput_p3_fev "$P3"
echo CAMPAIGN_DONE
