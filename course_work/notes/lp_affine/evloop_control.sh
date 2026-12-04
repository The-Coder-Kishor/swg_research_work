#!/bin/bash
# CHIP_RESULTS §5 fairness control: the affine bin 7-block and r3 8-block chip builds re-measured with the same
# event-loop host as the LP overlap runs (host/host_kern_lp_overlap.cpp; on a non-LP build no sentinel ever occurs, so
# it is a plain event-loop affine host), so that LP vs bin / r3 is compared host-for-host. affine_ref-checked.
# Launch (after lp_ovl): sbatch -J lp_ctrl --dependency=afterany:<lp_ovl job> -c1 --mem=2G --time=180 scripts/submit.sh bash notes/lp_affine/evloop_control.sh
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
RL=$REPO/scripts/run_hw_kern_lp2.sh
OV="--inflight 64 --pin 2"
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
for B in ga_bin_pe128_nb1_nk7_L2048_chip ga_r3_pe128_nb1_nk8_L2048_chip; do
  step env HOST_CU_TIMES=1 $RL $B mix 10000 2 corr_ev --reps 9 $OV
  step env HOST_CU_TIMES=1 $RL $B full 20000 3 tput_ev --reps 9 $OV
  step env HOST_CU_TIMES=1 POWER=1 $RL $B full 20000 3 pwr_ev --reps 1 --duration 60 $OV
done
echo "[done $(date +%T)]"
