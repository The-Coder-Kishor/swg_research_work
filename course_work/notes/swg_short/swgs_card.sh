#!/bin/bash
# Card campaign for the SWG-short chip (notes/swg_short/NOTES.md gate 5). Usage (inside card_wait_then.sh):
#   notes/swg_short/swgs_card.sh <build>     (host: host/bin/host_la_evloop_kb_swgs_nb<NB>_L256, HOST_BIN overrides)
# Safety: the first run (mix 10k @2/-3/-2/-1) must give 0 mismatches, else the campaign stops.
# Rows: correctness (mix / sw / adv / affedge / edge / pbsim at 2/-3/-2/-1; mix / adv / full at 2/-3/-2/-2 and 3/-1/-1/-1),
# headline full 200k s3 KB 256 @2/-3/-2/-1 (11 reps) and @2/-3/-2/-2, KB 1250 (balance) row, 20 s power at KB 256.
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
PY=$HOME/programs/miniconda/bin/python3
RA=$REPO/notes/swg_short/run_hw_swgs.sh; mkdir -p $REPO/logs/swg_short; LOG=$REPO/logs/swg_short/card_$B.log
EV="--inflight 8 --mode evloop --pin 2"
P1="2 -3 -2 -1"; P2="2 -3 -2 -2"; P3="3 -1 -1 -1"
run() { local pen=$1; shift; echo "== [$(date +%T)] PEN=$pen $*" >> $LOG
  env PEN="$pen" HOST_CU_TIMES=1 bash $RA $B "$@" $EV 2>&1 | tail -2 | cut -c1-500 >> $LOG; }
clk() { echo "[clk $(date +%T)] $(ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r platform 2>/dev/null | grep -iE 'DATA_CLK|KERNEL_CLK|data clk|kernel clk'" | tr '\n' ' ')" >> $LOG; }
run "$P1" mix 10000 2 corr_kb64 --reps 1 --kb 64
m=$($PY -c "import json;print(json.load(open('$REPO/results/${B}__mix_n10000_s2_corr_kb64.json'))['mismatches'])" 2>/dev/null)
[ "$m" = 0 ] || { echo "[campaign] STOP: first run mismatches=$m" >> $LOG; echo CAMPAIGN_ABORTED >> $LOG; exit 5; }
clk
run "$P1" full 200000 3 tput_kb256 --reps ${REPS:-11} --kb 256
run "$P1" edge 0 32 edge_kb4 --reps 1 --kb 4
run "$P1" sw 5000 5 sw_kb64 --reps 1 --kb 64
run "$P1" adv 5000 7 adv_kb64 --reps 1 --kb 64
run "$P1" affedge 2000 4 affedge_kb16 --reps 1 --kb 16
run "$P1" pbsim 5000 7 pbsim_kb64 --reps 1 --kb 64
run "$P1" mix 20000 5 corr_kb250 --reps 1 --kb 250
run "$P1" full 200000 3 tput_kb1250 --reps ${REPS:-11} --kb 1250
run "$P2" mix 10000 2 corr_p2_kb64 --reps 1 --kb 64
run "$P2" adv 5000 7 adv_p2_kb64 --reps 1 --kb 64
run "$P2" full 200000 3 tput_p2_kb256 --reps ${REPS:-11} --kb 256
run "$P3" mix 10000 2 corr_p3_kb64 --reps 1 --kb 64
run "$P3" adv 5000 7 adv_p3_kb64 --reps 1 --kb 64
run "$P3" full 20000 3 tput_p3_kb256 --reps 3 --kb 256
clk
echo "== [$(date +%T)] power" >> $LOG
env PEN="$P1" POWER=1 IDLE_PRE=10 HOST_CU_TIMES=1 bash $RA $B full 200000 3 pwr_kb256 --duration 20 --kb 256 $EV --idle-wait 10 2>&1 | tail -2 | cut -c1-500 >> $LOG
echo CARD_DONE >> $LOG
