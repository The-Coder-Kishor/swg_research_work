#!/bin/bash
# Public baseline (NOVELTY.md §2 column A): stock DP-HLS chip builds (per-PE TB banks, TB_SCHEME=0, no cuts, default
# memory mapping), measured with the same event-loop protocol as notes/fast/hw/evloop_campaign_gl.sh (GL, HW_RESULTS §6)
# and notes/lp_affine/evloop_control.sh (affine, CHIP_RESULTS §5b), plus a loaded-idle power window (--idle-wait 20).
#   GL  gl_perpe_pe128_nb1_nk2_L2048_stock: run_hw_gl_ev.sh, host_gl_evloop_nb1_L2048_lt, nw_ref oracle.
#   GA  ga_perpe_pe128_nb1_nk1_L2048_stock: run_hw_kern_lp3.sh, host_galp_ovl_idle_nb1_L2048_lt, affine_ref check.
# Launch: sbatch -J stock_camp -w node06 -c1 --mem=2G --time=240 scripts/submit.sh bash notes/stock/stock_campaign.sh
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
RG=$REPO/scripts/run_hw_gl_ev.sh; RA=$REPO/scripts/run_hw_kern_lp3.sh
EVA="--inflight 64 --mode evloop --pin 2"; OV="--inflight 64 --pin 2"
G=gl_perpe_pe128_nb1_nk2_L2048_stock; A=ga_perpe_pe128_nb1_nk1_L2048_stock
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
echo "[card $(date +%T)]"; ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>&1 | head -30; ps -eo user,pid,pcpu,etime,comm --sort=-pcpu | head -12"; squeue | head -20
# ---- global linear stock, 2 CUs x 1 block
step env KEEP_KERNEL=1 $RG $G mix 10000 2 corr_ev --reps 1 $EVA
step env KEEP_KERNEL=1 $RG $G edge 2000 4 edge_ev --reps 1 $EVA
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 $RG $G full 20000 3 tput_ev --reps 11 $EVA --idle-wait 20
step env REF_KERNEL=$REPO/results/${G}__full_n20000_s3_tput_ev.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RG $G full 20000 3 pwr_ev --reps 1 --duration 60 $EVA --idle-wait 20
# ---- global affine stock, 1 CU x 1 block
step env HOST_CU_TIMES=1 $RA $A mix 10000 2 corr_ev --reps 9 $OV
step env HOST_CU_TIMES=1 $RA $A affedge 1000 4 edge_ev --reps 1 $OV
step env HOST_CU_TIMES=1 $RA $A edge 0 32 edgeset_ev --reps 1 $OV
step env HOST_CU_TIMES=1 $RA $A full 20000 3 tput_ev --reps 9 $OV --idle-wait 20
step env HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RA $A full 20000 3 pwr_ev --reps 1 --duration 60 $OV --idle-wait 20
echo "[done $(date +%T)]"
