#!/bin/bash
# Chip campaign for the affine / two-piece fixed-cycle-cut builds (notes/affine_tp_fast/RESULTS.md §4), and the same
# protocol on the pre-cut chip xclbins (same session, same host binaries) for a clean before/after.
# Event-loop hosts (unchanged layouts at NB1, see RESULTS.md §1):
#   ga_* : scripts/run_hw_kern_lp3.sh, host/bin/host_galp_ovl_idle_nb1_L2048_lt (event loop; LP fallback overlapped),
#          affine_ref check on every run.
#   tp_* : scripts/run_hw_tp_ev.sh, host/bin/host_tp_evloop_idle_nb1_L2048_lt (event loop), tp_ref check; full-20k runs
#          are first byte-compared with the pre-cut build's tp_ref-checked output (REF_KERNEL), tp_ref otherwise.
# Per build: correctness sets, full 20k s3 x 9 timed passes (+20 s loaded idle), then 20 s pre-host power + 20 s
# loaded-idle (--idle-wait 20) + 60 s sustained with 1 s board-power samples. Run tag suffix _fev (no old file is
# overwritten). Card lock / idle check are in the runners.
# Launch: sbatch -J atf_camp -w node06 -c1 --mem=2G --time=<min> scripts/submit.sh bash notes/affine_tp_fast/hw_campaign.sh <build>...
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
RA=$REPO/scripts/run_hw_kern_lp3.sh; RT=$REPO/scripts/run_hw_tp_ev.sh
OV="--inflight 64 --pin 2"; EVA="--inflight 64 --mode evloop --pin 2"
MO="2 -4 -4 -2 -24 -1"; A5="1 -19 -39 -3 -81 -1"
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
echo "[card $(date +%T)]"; ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>&1 | head -30; ps -eo user,pid,pcpu,etime,comm --sort=-pcpu | head -12"
for B in "$@"; do
  echo "[build $(date +%T)] $B"
  BP=$REPO/builds/$B/build_params.txt
  case $B in
  ga_*)
    step env HOST_CU_TIMES=1 $RA $B mix 10000 2 corr_fev --reps 9 $OV
    step env HOST_CU_TIMES=1 $RA $B affedge 1000 4 edge_fev --reps 3 $OV
    step env HOST_CU_TIMES=1 $RA $B edge 0 32 edgeset_fev --reps 3 $OV
    if grep -q -- "-DTB_LP=1" $BP; then
      step env HOST_CU_TIMES=1 $RA $B adv 0 33 adv_fev --reps 3 $OV --fb-verify 31
      step env HOST_CU_TIMES=1 $RA $B repeat 2000 35 repeat_fev --reps 9 $OV
    fi
    step env HOST_CU_TIMES=1 $RA $B full 20000 3 tput_fev --reps 9 $OV --idle-wait 20
    step env HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RA $B full 20000 3 pwr_fev --reps 1 --duration 60 $OV --idle-wait 20
    ;;
  tp_*)
    case $B in tp_bin_*) P0=tp_bin_pe128_nb1_nk4_L2048_oh;; *) P0=tp_r3_pe128_nb1_nk5_L2048_oh_sep;; esac
    REF=$REPO/results/${P0}__full_n20000_s3_tput3.kernel.txt.gz
    step env PEN="$MO" KEEP_KERNEL=1 $RT $B mix 10000 2 corr_fev --reps 1 $EVA
    step env PEN="$A5" KEEP_KERNEL=1 $RT $B mix 10000 2 corr_asm5_fev --reps 1 $EVA
    step env PEN="$MO" KEEP_KERNEL=1 $RT $B tpedge 1000 4 edge_fev --reps 1 $EVA
    step env PEN="$A5" KEEP_KERNEL=1 $RT $B tpedge 1000 4 edge_asm5_fev --reps 1 $EVA
    step env PEN="$MO" KEEP_KERNEL=1 $RT $B tpadv 400 6 adv_fev --reps 1 $EVA
    step env PEN="$A5" KEEP_KERNEL=1 $RT $B full 2000 5 full_asm5_fev --reps 1 $EVA
    # hardware output vs the pre-cut build's event-loop hardware output on the same sets (all lines, overflow incl.)
    for p in mix_n10000_s2_corr mix_n10000_s2_corr_asm5 tpedge_n1000_s4_edge tpedge_n1000_s4_edge_asm5 tpadv_n400_s6_adv full_n2000_s5_full_asm5; do
      a=$REPO/results/${P0}__${p}_ev.kernel.txt.gz; b=$REPO/results/${B}__${p}_fev.kernel.txt.gz
      if [ -f $a ] && [ -f $b ] && cmp -s <(zcat $a) <(zcat $b); then echo "[cmp] $B $p: byte-identical to pre-cut $P0 hardware output"
      else echo "[cmp] $B $p: DIFFERENT or missing ($a vs $b)"; fi
    done
    step env PEN="$MO" HOST_CU_TIMES=1 REF_KERNEL=$REF $RT $B full 20000 3 tput_fev --reps 9 $EVA --idle-wait 20
    step env PEN="$MO" HOST_CU_TIMES=1 REF_KERNEL=$REF POWER=1 IDLE_PRE=20 $RT $B full 20000 3 pwr_fev --reps 1 --duration 60 $EVA --idle-wait 20
    ;;
  esac
done
echo "[done $(date +%T)]"
