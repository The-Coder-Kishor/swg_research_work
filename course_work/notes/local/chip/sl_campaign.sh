#!/bin/bash
# SW chip-scale campaign (notes/local/CHIP_RESULTS.md): event-loop host protocol of notes/stock/stock_campaign.sh /
# notes/fast/hw/evloop_campaign_gl.sh, sw_ref oracle via scripts/run_hw_sl_ev.sh. One build per argument.
# Per build: corr (mix 10k s2), sw (END-heavy 2k s5), full 20k s3 x 11 timed passes (oracle-checked, kernel kept),
# then 20 s pre-host power + 20 s loaded-idle (--idle-wait 20) + 60 s sustained with power, pwr output byte-compared.
# Launch: sbatch -J slcamp -w node06 -c1 --mem=2G --time=600 scripts/submit.sh bash notes/local/chip/sl_campaign.sh <build>...
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
RS=$REPO/scripts/run_hw_sl_ev.sh
EVA="--inflight 64 --mode evloop --pin 2"
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
echo "[card $(date +%T)]"; ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>&1 | head -30; ps -eo user,pid,pcpu,etime,comm --sort=-pcpu | head -12"
for B in "$@"; do
  echo "[build $(date +%T)] $B"
  step env KEEP_KERNEL=1 $RS $B mix 10000 2 corr_ev --reps 1 $EVA
  step env KEEP_KERNEL=1 $RS $B sw 2000 5 sw_ev --reps 1 $EVA
  step env KEEP_KERNEL=1 HOST_CU_TIMES=1 $RS $B full 20000 3 tput_ev --reps 11 $EVA --idle-wait 20
  step env REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_ev.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RS $B full 20000 3 pwr_ev --reps 1 --duration 60 $EVA --idle-wait 20
done
echo "[done $(date +%T)]"
