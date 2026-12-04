#!/bin/bash
# (2026-11-30 copy for pes7b: s3 changed the score path — negated-score registers — so its scoring range needs its own BWA-MEM rows; adds an adv set)
# (1/-4/-6/-1, accepted by the 5-bit host) so the cell can state its scoring range with a measured number.
R=/home/aditya.shankar/genomic_ternary_packing_idea; cd $R; B=la_bin_pe256_nb2_nk4_L256_swgpes7b
export HOST_BIN=$R/host/bin/host_la_evloop_kb_swgs_nb2_L256
for a in "mix 10000 2 corr_bwa_kb64 --reps 1 --kb 64" "adv 5000 7 adv_bwa_kb64 --reps 1 --kb 64" "full 200000 3 tput_bwa_kb1250 --reps 11 --kb 1250"; do
  PEN="1 -4 -6 -1" bash notes/swg_short/run_hw_swgs.sh $B $a --inflight 8 --mode evloop --pin 2 2>&1 | tail -3 | cut -c1-300 >> logs/swg_short3/bwa_card_pes7b.log
done; echo DONE >> logs/swg_short3/bwa_card_pes7b.log
