#!/bin/bash
# Runs ON node08 (called by run/card_run.sh after `u50`): check the U50 is at the given BDF, take the card lock, run
# the bundle's run_perf.sh against that BDF. Usage: card_remote.sh <unpacked_bundle_dir> <bdf>
set -eo pipefail
R=${1:?bundle dir}; BDF=${2:?bdf}
xbutil examine 2>/dev/null | grep -q "\[$BDF\].*u50" || { echo "[card] no U50 at $BDF:"; xbutil examine 2>&1 | sed -n '/Devices present/,$p'; exit 5; }
exec 9>/tmp/swg_card_$(id -u).lock; flock 9
echo "[card] host $(hostname) XRT $XILINX_XRT  U50 $BDF"
# power / temperature guard for the whole run (run/card_guard.sh), samples kept in $R/power_guard.csv
VADD=$(dirname "$(readlink -f "$0")")/../builds/vadd/vadd.xclbin
bash $(dirname "$(readlink -f "$0")")/card_guard.sh $BDF $R/power_guard.csv & G=$!
# On every exit (success, failed run, crash): stop the guard (it finishes a reload it has started), then park the card
# on vadd, so a failed run never leaves CUs or the SWG xclbin (23-28 W idle) on the card; keep the run's exit code.
# set +e: under set -e the failing wait (143, the killed guard) would otherwise end the trap before `exit $rc`.
finish() { local rc=$?; set +e; kill $G 2>/dev/null; wait $G 2>/dev/null
  xbutil program -d $BDF -u $VADD >/dev/null 2>&1 && echo "[card] parked on vadd xclbin"; exit $rc; }
trap finish EXIT
cd $R && XRT_ROOT=$XILINX_XRT BDF=$BDF WORK=$R/run bash $R/run_perf.sh
echo "[card] guard peak: $(awk 'NR>1 && $2+0>0 {if($2>p)p=$2; if($3>i)i=$3; if($4>t)t=$4} END{printf "%.1f W, 12V %.2f A, FPGA %d C", p, i, t}' $R/power_guard.csv)"
