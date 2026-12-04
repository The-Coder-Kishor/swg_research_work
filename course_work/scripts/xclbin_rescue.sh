#!/bin/bash
# Re-run the final xclbinutil packaging step of a v++ link that died only because XRT's xclbinutil
# could not load on RHEL (libboost 1.71). Usage (on the build's node): xclbin_rescue.sh <scratch_build_dir>
set -eo pipefail
cd "$1"
CMD=$(grep -h "Command Line: xclbinutil" _x/logs/link/v++.log | tail -1 | sed 's/.*Command Line: //')
[ -n "$CMD" ] || { echo "no xclbinutil command found"; exit 1; }
echo "running: $XILINX_VITIS/bin/$CMD" | cut -c1-200
unset XILINX_XRT; eval "$XILINX_VITIS/bin/$CMD"
