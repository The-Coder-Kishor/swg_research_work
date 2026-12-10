#!/bin/bash
# Diagnostic: run a finished build on the U50 with its DATA_CLK (kernel clock) request lowered to F MHz
# (xclbinutil --replace-section CLOCK_FREQ_TOPOLOGY). Only for F <= the build's routed (auto-scaled) clock: never an overclock.
# Usage: bash run/card_clk_sweep.sh <build_name> <MHz> [<MHz> ...]   -> results/card/sweep_<build>_<MHz>/
set -o pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); NAME=${1:?build}; shift
for F in "$@"; do
  D=$REPO/results/card/sweep_${NAME}_$F; rm -rf $D; mkdir -p $D
  tar -C $D --strip-components=1 -xzf $REPO/dist/$NAME.tar.gz; cp $REPO/run/run_perf.sh $D/
  mv $D/$NAME.xclbin $D/orig.xclbin
  ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; cd $D && xclbinutil --input orig.xclbin --dump-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --quiet --force'" >/dev/null 2>&1
  R=$(grep -A2 '"m_freq_Mhz"' $D/clk.json | grep -B1 '"DATA"' | grep -oE '[0-9]+')
  [ "$F" -le "$R" ] || { echo "[sweep] $NAME: $F MHz > routed $R MHz, refused"; continue; }
  sed -i "s/\"m_freq_Mhz\": \"$R\"/\"m_freq_Mhz\": \"$F\"/" $D/clk.json
  ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; cd $D && xclbinutil --input orig.xclbin --replace-section CLOCK_FREQ_TOPOLOGY:JSON:clk.json --output sweep_${NAME}_$F.xclbin --quiet --force'" >/dev/null 2>&1
  rm -f $D/orig.xclbin
  ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; PMAX=${PMAX:-75} I12MAX=${I12MAX:-6.25} TMAX=${TMAX:-85} bash $REPO/run/card_remote.sh $D 0000:02:00.1'" 2>&1 \
    | grep -vE "terminal process|job control|tcsetattr|cu_done" > $D/card.log
  ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; xbutil program -d 0000:02:00.1 -u $REPO/builds/vadd/vadd.xclbin'" >/dev/null 2>&1
  echo "[sweep] $NAME @ $F MHz (routed $R): passes=$(grep -c cu_done $D/run/tput.err 2>/dev/null)/23 $(grep -E '^tput|Bus error|system_error|what\(\)' $D/card.log $D/run/tput.err 2>/dev/null | head -2 | sed 's/.*: //' | tr '\n' ' ')"
done
