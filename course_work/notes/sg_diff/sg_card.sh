#!/bin/bash
# Card campaign for dphls_sg_diff builds (FAST_KB host): semi-global protocol of notes/semiglobal/sg_campaign.sh
# (map 10k s2, sgtie 2k s5, sgedge, full 20k s3 x 11 timed passes oracle-checked, 60 s sustained with power,
# byte-compared with the checked pass) + mix 10k s2, with the GL KB event-loop host (--kb 64, inflight 8 as notes/ioov).
# Usage: notes/sg_diff/sg_card.sh <build>   (run behind notes/reloc/card_wait_then.sh; log logs/sgd_card_<build>.log)
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
RS=$REPO/scripts/run_hw_sg_ev.sh
B=$1; NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
export HOST_BIN=$REPO/host/bin/host_gl_fast_evloop_kb_nb${NB}_L2048_lt
EVA="--inflight 8 --mode evloop --pin 2 --kb 64"
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
echo "[card $(date +%T)] host $HOST_BIN"
step env KEEP_KERNEL=1 $RS $B map 10000 2 corr_evkb --reps 1 $EVA
step env KEEP_KERNEL=1 $RS $B sgtie 2000 5 tie_evkb --reps 1 $EVA
step env KEEP_KERNEL=1 $RS $B sgedge 0 1 edge_evkb --reps 1 --inflight 8 --mode evloop --pin 2 --kb 16
step env KEEP_KERNEL=1 $RS $B mix 10000 2 corrmix_evkb --reps 1 $EVA
step env KEEP_KERNEL=1 HOST_CU_TIMES=1 $RS $B full 20000 3 tput_evkb --reps 11 $EVA --idle-wait 20
step env REF_KERNEL=$REPO/results/${B}__full_n20000_s3_tput_evkb.kernel.txt.gz HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RS $B full 20000 3 pwr_evkb --reps 1 --duration 60 $EVA --idle-wait 20
echo "[done $(date +%T)]"
