#!/bin/bash
# Runs ON node08 (called by run/card_run.sh after `u50`): check the U50 is at the given BDF, take the card lock, run
# the bundle's run_perf.sh against that BDF. Usage: card_remote.sh <unpacked_bundle_dir> <bdf>
set -eo pipefail
R=${1:?bundle dir}; BDF=${2:?bdf}
xbutil examine 2>/dev/null | grep -q "\[$BDF\].*u50" || { echo "[card] no U50 at $BDF:"; xbutil examine 2>&1 | sed -n '/Devices present/,$p'; exit 5; }
exec 9>/tmp/swg_card_$(id -u).lock; flock 9
echo "[card] host $(hostname) XRT $XILINX_XRT  U50 $BDF"
cd $R && XRT_ROOT=$XILINX_XRT BDF=$BDF WORK=$R/run bash $R/run_perf.sh
