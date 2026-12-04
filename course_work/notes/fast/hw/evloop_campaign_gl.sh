#!/bin/bash
# notes/fast/HW_RESULTS.md §6: global-linear chip points re-measured with the single-event-loop host
# (host/host_gl_fast_evloop.cpp, --mode evloop --pin 2 --inflight 64), back to back in one job, on the existing xclbins.
#   Part 1, correctness per build: mix 10k seed 2 (corr) and edge seed 4 (15 distinct pairs), nw_ref oracle.
#   Part 2, back to back: full 20k seed 3, 11 timed passes (oracle-checked, kept as reference), then 60 s sustained with
#     board power, preceded by 20 s pre-load idle sampling and a 20 s idle window with the xclbin loaded (--idle-wait).
#   Control: the old per-CU-thread host (host_gl_fast_nb*_L2048_lt) on the headline pair, same settings.
#   Replicate: the headline pair with the event-loop host again, reverse order, at the end (drift check).
# Launch: sbatch -J glev_camp -c1 --mem=2G --time=300 scripts/submit.sh bash notes/fast/hw/evloop_campaign_gl.sh
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
R=$REPO/scripts/run_hw_gl_ev.sh
EVA="--inflight 64 --mode evloop --pin 2"
A=gl_r3_pe128_nb4_nk5_L2048_fall_ii2; B=gl_bin_pe128_nb2_nk7_L2048_fall_ii2
C=gl_r3_pe128_nb4_nk4_L2048_fall;     D=gl_bin_pe128_nb2_nk7_L2048_fall
E=gl_r3_pe128_nb4_nk4_L2048;          F=gl_bin_pe128_nb2_nk7_L2048
G=gl_perpe_pe128_nb1_nk1_L2048
BUILDS="$A $B $C $D $E $F $G"
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
echo "[card $(date +%T)]"; ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>&1 | head -30; ps -eo user,pid,pcpu,etime,comm --sort=-pcpu | head -12"; squeue | head -20
for X in $BUILDS; do
  step env KEEP_KERNEL=1 $R $X mix 10000 2 corr_ev --reps 1 $EVA
  step env KEEP_KERNEL=1 $R $X edge 2000 4 edge_ev --reps 1 $EVA
done
perf() {  # build tag hostbin
  local X=$1 T=$2 H=$3 REF=$REPO/results/${1}__full_n20000_s3_tput_ev.kernel.txt.gz
  local HB=${H:+HOST_BIN=$H} IA="$EVA --idle-wait 20"; [ -n "$H" ] && IA="--inflight 64"
  if [ "$T" = ev ]; then step env KEEP_KERNEL=1 HOST_CU_TIMES=1 $HB $R $X full 20000 3 tput_$T --reps 11 $IA
  else step env REF_KERNEL=$REF HOST_CU_TIMES=1 $HB $R $X full 20000 3 tput_$T --reps 11 $IA; fi
  step env REF_KERNEL=$REF HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $HB $R $X full 20000 3 pwr_$T --reps 1 --duration 60 $IA
}
perf $A ev; perf $B ev
perf $A old $REPO/host/bin/host_gl_fast_nb4_L2048_lt
perf $B old $REPO/host/bin/host_gl_fast_nb2_L2048_lt
perf $C ev; perf $D ev; perf $E ev; perf $F ev; perf $G ev
# replicate of the headline pair, reverse order (event-loop host; tput only)
step env REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_ev.kernel.txt.gz HOST_CU_TIMES=1 $R $B full 20000 3 tput_ev2 --reps 11 $EVA
step env REF_KERNEL=$REPO/results/${A}__full_n20000_s3_tput_ev.kernel.txt.gz HOST_CU_TIMES=1 $R $A full 20000 3 tput_ev2 --reps 11 $EVA
echo "[done $(date +%T)]"
