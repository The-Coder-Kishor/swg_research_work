#!/bin/bash
# 2026-11-30: does a 294 MHz stamp run at the 290 MHz clock_wiz table step? Same kb1250 row on pes7b stamped 294 vs 290.
R=/home/aditya.shankar/genomic_ternary_packing_idea; cd $R; export HOST_BIN=$R/host/bin/host_la_evloop_kb_swgs_nb2_L256
L=logs/swg_short3/clk_floor_check.log
for B in la_bin_pe256_nb2_nk4_L256_swgpes7b_f290 la_bin_pe256_nb2_nk4_L256_swgpes7b; do
  echo "== $B" >> $L
  PEN="2 -3 -2 -1" bash notes/swg_short/run_hw_swgs.sh $B full 200000 3 tput_kb1250_clkchk --reps 11 --kb 1250 --inflight 8 --mode evloop --pin 2 2>&1 | tail -2 | cut -c1-200 >> $L
  ssh node08 "source /opt/xilinx/xrt/setup.sh >/dev/null; xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>/dev/null | grep -i -A1 'DATA_CLK\|clock'" | head -6 >> $L
done; echo DONE >> $L
