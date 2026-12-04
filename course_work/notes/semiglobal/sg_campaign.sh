#!/bin/bash
# Semi-global linear chip-scale campaign (notes/semiglobal/RESULTS.md): event-loop protocol of notes/local/chip/sl_campaign.sh
# (notes/stock/stock_campaign.sh), semiglobal_ref oracle via scripts/run_hw_sg_ev.sh. One build per argument.
# Per build: corr (mapper-shaped map 10k s2), tie-heavy sgtie 2k s5, sgedge, full 20k s3 x 11 timed passes
# (oracle-checked, kernel kept), then 20 s pre-host power + 20 s loaded-idle (--idle-wait 20) + 60 s sustained with
# power, pwr output byte-compared with the checked tput output.
# Launch: sbatch -J sgcamp -w node06 -c1 --mem=2G --time=600 scripts/submit.sh bash notes/semiglobal/sg_campaign.sh <build>...
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
RS=$REPO/scripts/run_hw_sg_ev.sh
EVA="--inflight 64 --mode evloop --pin 2"
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
echo "[card $(date +%T)]"; ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>&1 | head -30; ps -eo user,pid,pcpu,etime,comm --sort=-pcpu | head -12"
for B in "$@"; do
  echo "[build $(date +%T)] $B"
  step env KEEP_KERNEL=1 $RS $B map 10000 2 corr_ev --reps 1 $EVA
  step env KEEP_KERNEL=1 $RS $B sgtie 2000 5 tie_ev --reps 1 $EVA
  step env KEEP_KERNEL=1 $RS $B sgedge 0 1 edge_ev --reps 1 $EVA
  step env KEEP_KERNEL=1 HOST_CU_TIMES=1 $RS $B full 20000 3 tput_ev --reps 11 $EVA --idle-wait 20
  step env REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_ev.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RS $B full 20000 3 pwr_ev --reps 1 --duration 60 $EVA --idle-wait 20
done
echo "[done $(date +%T)]"
