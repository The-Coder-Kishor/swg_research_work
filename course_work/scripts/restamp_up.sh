#!/bin/bash
# scripts/restamp_up.sh (2026-11-30): stamp DATA_CLK of a build's xclbin UP to <MHz>, only when the routed design was
# timing-signed at or above it. Signed value = the v++ "AUTO-FREQ-SCALING-08 ... clk_kernel_00_unbuffered_net, the auto
# scaled frequency X MHz exceeds the original specified frequency" line (a build whose kernel clock was redefined tighter
# than 3.333 ns by an opt_design pre-hook, e.g. scripts/tcl/kclk_3p0.tcl). Refuses if <MHz> > X or if <MHz> is not an
# XRT clock_wiz table step (multiples of 5 MHz in 10..430; xrt-2.14 driver/xocl/subdev/clock_wiz.c frequency_table).
# XRT programs the MMCM from the xclbin CLOCK_FREQ_TOPOLOGY and treats that value as the max (icap.c).
# Run on the card host (xclbinutil needs its boost): ssh node08 bash <repo>/scripts/restamp_up.sh ... Output: builds/<build>_f<MHz>/.
# Usage: scripts/restamp_up.sh <build_name> <MHz>
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; F=$2; [ -n "$F" ] || { echo "usage: $0 <build> <MHz>"; exit 2; }
[ $((F % 5)) -eq 0 ] && [ $F -ge 10 ] && [ $F -le 430 ] || { echo "refusing: $F MHz is not a clock_wiz table step"; exit 3; }
SIGNED=$(grep -h "AUTO-FREQ-SCALING-08\] For clock clk_kernel_00_unbuffered_net" $REPO/builds/$B/vpp_link.log | head -1 | grep -o "auto scaled frequency [0-9.]*" | awk '{print $4}')
[ -n "$SIGNED" ] || { echo "refusing: no signed auto-scaled kernel frequency above the target in builds/$B/vpp_link.log"; exit 4; }
$HOME/programs/miniconda/bin/python3 -c "import sys; sys.exit(0 if $F <= $SIGNED else 1)" || { echo "refusing: $F MHz > signed $SIGNED MHz"; exit 5; }
SRC=$(ls $REPO/builds/$B/*.xclbin | grep -v link | head -1)
DST=$REPO/builds/${B}_f$F; mkdir -p $DST
source /opt/xilinx/xrt/setup.sh >/dev/null
T=$(mktemp -d); cd $T
xclbinutil --input $SRC --dump-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --force >/dev/null
$HOME/programs/miniconda/bin/python3 - <<PY
import json
d=json.load(open("clk.json")); cl=d["clock_freq_topology"]["m_clock_freq"]
n=0
for c in cl:
    if c["m_type"]=="DATA":
        print("DATA clock", c["m_freq_Mhz"], "->", $F); c["m_freq_Mhz"]=str($F); n+=1
assert n==1, n
json.dump(d,open("clk.json","w"),indent=1)
PY
xclbinutil --input $SRC --replace-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --output $DST/${B}_f$F.xclbin --force >/dev/null
xclbinutil --info --input $DST/${B}_f$F.xclbin > $DST/${B}_f$F.xclbin.info
cd /; rm -rf $T
echo "source_build=$B restamped_up_mhz=$F signed_mhz=$SIGNED" > $DST/RESTAMPED.txt
cp $REPO/builds/$B/vpp_link.log $DST/ 2>/dev/null || true
grep -A3 DATA_CLK $DST/*.info | grep Freq
