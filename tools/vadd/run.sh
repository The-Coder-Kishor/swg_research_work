#!/bin/bash
# Run the vadd board check on node08's U50 (from the login node): bash tools/vadd/run.sh [n]
REPO=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd); BDF=${U50_BDF:-0000:02:00.1}
ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; cd $REPO/tools/vadd; \
  xbutil examine -d $BDF -r electrical thermal firewall 2>&1 | grep -E \"FPGA  |  Power  |Level\"; \
  ./vadd_host $REPO/builds/vadd/vadd.xclbin $BDF ${1:-16777216}; \
  xbutil examine -d $BDF -r electrical thermal firewall 2>&1 | grep -E \"FPGA  |  Power  |Level\"'" 2>&1 | grep -vE "job control|process group"
