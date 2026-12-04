#!/bin/bash
# make_xclbin.sh (2026-11-14): xclbin for an externally implemented ulp: copy of <src_build>'s xclbin (same connectivity,
# e.g. any NB4 NK1 chase3 build) with BITSTREAM replaced by <partial.bit> (write_bitstream -cell level0_i/ulp output) and
# the DATA clock set to <MHz>. Verified: v++ --reuse_impl writes a partial.bit byte-identical (except the header
# timestamp) to the BITSTREAM section of the normal xclbin from the same DCP. Runs xclbinutil on node08 (XRT).
# Usage: [HBM_MHZ=<int>] notes/rapidwright/reloc_cu/make_xclbin.sh <src_build> <partial.bit abs> <MHz int> <new_build>
#   HBM_MHZ also rewrites the SYSTEM clock hbm_aclk (scalable system clock; needed if the new DCP fails the hbm clock at 450).
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
SB=$1; BIT=$2; F=$3; NB=$4
SRC=$(ls $REPO/builds/$SB/*.xclbin | grep -v link | head -1)
DST=$REPO/builds/$NB; mkdir -p $DST
sed -E "1s/^NAME=[^ ]+/NAME=$NB/" $REPO/builds/$SB/build_params.txt | head -1 > $DST/build_params.txt
echo "MAKE_XCLBIN src=$SB bit=$BIT data_mhz=$F hbm_mhz=${HBM_MHZ:-unchanged}" >> $DST/build_params.txt
cp $REPO/builds/$SB/link.cfg $DST/
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
T=\$(mktemp -d); cd \$T
xclbinutil --input $SRC --dump-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --force >/dev/null
\$HOME/programs/miniconda/bin/python3 - <<PY
import json
d=json.load(open("clk.json"))
for c in d["clock_freq_topology"]["m_clock_freq"]:
    if c["m_type"]=="DATA": print("DATA clock", c["m_freq_Mhz"], "->", $F); c["m_freq_Mhz"]=str($F)
    if c["m_type"]=="SYSTEM" and "${HBM_MHZ:-}": print("SYSTEM clock", c["m_name"], c["m_freq_Mhz"], "->", "${HBM_MHZ:-}"); c["m_freq_Mhz"]=str("${HBM_MHZ:-}")
json.dump(d,open("clk.json","w"),indent=1)
PY
xclbinutil --input $SRC --replace-section BITSTREAM:RAW:$BIT --replace-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --output $DST/$NB.xclbin --force >/dev/null
xclbinutil --info --input $DST/$NB.xclbin > $DST/$NB.xclbin.info
cd /; rm -rf \$T
REMOTE
grep -E "Name:|Frequency:" $DST/$NB.xclbin.info | head -6
