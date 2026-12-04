#!/bin/bash
# Make a card bundle whose kernel clock (DATA_CLK in the xclbin's CLOCK_FREQ_TOPOLOGY) is lowered to <MHz>.
# Lowering a clock is timing-safe; XRT programs this frequency at xclbin load. Used to ramp a new build up to its
# full clock while watching card power (run/card_guard.sh). Runs xclbinutil on node08 (/home is shared).
#   bash tools/xclbin_setclk.sh <build_name> <MHz>   ->  dist/<build_name>_clk<MHz>.tar.gz
set -eo pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); O=${1:?build}; F=${2:?MHz}; N=${O}_clk$F
S=$REPO/out/setclk; mkdir -p $S; rm -rf $S/$O $S/$N; tar -C $S -xzf $REPO/dist/$O.tar.gz; mv $S/$O $S/$N
ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; xclbinutil --input $S/$N/$O.xclbin --dump-section CLOCK_FREQ_TOPOLOGY:JSON:$S/$N.clk.json --force >/dev/null'" 2>/dev/null
python3 - $S/$N.clk.json $F <<'P'
import json, sys
p, f = sys.argv[1], sys.argv[2]; d = json.load(open(p)); n = 0
for c in d["clock_freq_topology"]["m_clock_freq"]:
    if c["m_name"] == "DATA_CLK":
        assert int(f) <= int(c["m_freq_Mhz"]), "only lowering is timing-safe"; c["m_freq_Mhz"] = f; n += 1
assert n == 1; json.dump(d, open(p, "w"), indent=4)
P
ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; xclbinutil --input $S/$N/$O.xclbin --replace-section CLOCK_FREQ_TOPOLOGY:JSON:$S/$N.clk.json --output $S/$N/$N.xclbin --force >/dev/null; xclbinutil --info --input $S/$N/$N.xclbin | grep -A3 \"Name:      DATA_CLK\" | grep Freq'" 2>&1 | grep -vE "job control|process group"
rm -f $S/$N/$O.xclbin; tar -C $S -czf $REPO/dist/$N.tar.gz $N; rm -rf $S/$N; echo "dist/$N.tar.gz"
