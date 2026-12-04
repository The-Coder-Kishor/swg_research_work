#!/bin/bash
# Make an iso-frequency copy of a build's xclbin: DATA_CLK set to <MHz> (default 250). Only lowers the clock:
# refuses if the timing-closed (auto-scaled) frequency is below the target. Runs xclbinutil on node08.
# Usage: scripts/restamp_clock.sh <build_name> [MHz]   -> builds/<build_name>_f<MHz>/ (xclbin + copied reports link)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; F=${2:-250}
SRC=$(ls $REPO/builds/$B/*.xclbin | grep -v link | head -1)
DST=$REPO/builds/${B}_f$F; mkdir -p $DST
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
T=\$(mktemp -d); cd \$T
xclbinutil --input $SRC --dump-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --force >/dev/null
\$HOME/programs/miniconda/bin/python3 - <<PY
import json,sys
d=json.load(open("clk.json")); cl=d["clock_freq_topology"]["m_clock_freq"]
for c in cl:
    if c["m_type"]=="DATA":
        cur=int(c["m_freq_Mhz"])
        if cur < $F: sys.exit(f"achieved DATA clock {cur} MHz < target $F MHz: refusing")
        print("DATA clock", cur, "->", $F); c["m_freq_Mhz"]=str($F)
json.dump(d,open("clk.json","w"),indent=1)
PY
xclbinutil --input $SRC --replace-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --output $DST/${B}_f$F.xclbin --force >/dev/null
xclbinutil --info --input $DST/${B}_f$F.xclbin > $DST/${B}_f$F.xclbin.info
cd /; rm -rf \$T
REMOTE
echo "source_build=$B restamped_mhz=$F" > $DST/RESTAMPED.txt
grep -A3 DATA_CLK $DST/*.info | grep Freq
