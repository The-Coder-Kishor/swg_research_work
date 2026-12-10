#!/bin/bash
# Runs ON node08 (called by run/card_dphls_stock.sh after `u50`). Stock DP-HLS local affine host runs on the U50.
# Usage: card_dphls_stock_remote.sh <results_dir> <xclbin> <NB> <NK> <L> "<kind:n:seed ...>" "<match mismatch open extend>"
# Builds the event-loop host (course_work/host/host_la_evloop.cpp, no LONG_TILE: idx int16, TYPE_FRAC_BITS 4) into
# <results_dir>/run/, takes the card locks (/tmp/swg_card_<uid>.lock as run/card_remote.sh, and /tmp/$USER-u50.lock as
# the course scripts), waits until every CU on the card is idle, runs the power guard (run/card_guard.sh), then per set:
#   full: tput_<T> (--reps TREPS) and, if PWR_S > 0, pwr_<T> (--reps 1 --duration PWR_S --idle-wait 10)
#   other kinds: corr_<T> (--reps 1)
# all with --mode evloop --pin 2 --inflight 64. Parks the card on builds/vadd/vadd.xclbin at the end.
set -eo pipefail
R=${1:?}; XCL=${2:?}; NB=${3:?}; NK=${4:?}; L=${5:?}; SETS=${6:?}; read -r PM PX PO PG <<< "${7:?}"
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); BDF=${BDF:-0000:02:00.1}; W=$R/run
source ${XILINX_XRT:-/opt/xilinx/xrt}/setup.sh >/dev/null
xbutil examine 2>/dev/null | grep -q "\[$BDF\].*u50" || { echo "[stock] no U50 at $BDF"; exit 5; }
HOST=$W/host_la_evloop_nb${NB}_L${L}
if [ ! -x $HOST ]; then
  g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=4 \
    -I$XILINX_XRT/include $REPO/course_work/host/host_la_evloop.cpp -o $HOST.tmp \
    -L$XILINX_XRT/lib -lxrt_coreutil -pthread -Wl,-rpath,$XILINX_XRT/lib && mv $HOST.tmp $HOST
fi
xclbinutil --info --input $XCL > $R/xclbinutil_info.txt 2>&1 || true
echo "[stock] $(hostname) XRT $XILINX_XRT host $HOST; waiting for the card lock $(date +%T)"
exec 9>/tmp/swg_card_$(id -u).lock; flock 9
exec 8>/tmp/$USER-u50.lock; flock 8
# card must be idle (another user's job may be on it): every CU IDLE and usage counters unchanged over 5 s
for attempt in $(seq 1 60); do
  a=$(xbutil examine -d $BDF -r dynamic-regions 2>/dev/null | grep -E '^\s+[0-9]+\s' || true); sleep 5
  b=$(xbutil examine -d $BDF -r dynamic-regions 2>/dev/null | grep -E '^\s+[0-9]+\s' || true)
  if [ "$a" = "$b" ] && { [ -z "$b" ] || ! echo "$b" | grep -qv IDLE; }; then break; fi
  echo "[stock] card busy, waiting ($attempt)"; sleep 55
done
echo "[stock] card lock taken $(date +%T) load $(cut -d' ' -f1-3 /proc/loadavg)"
PMAX=${PMAX:-75} I12MAX=${I12MAX:-6.25} TMAX=${TMAX:-85} HOSTPAT="/run/host_la_evloop" \
  bash $REPO/run/card_guard.sh $BDF $R/power_guard.csv & G=$!
park() { kill $G 2>/dev/null || true
  xbutil program -d $BDF -u $REPO/builds/vadd/vadd.xclbin >/dev/null 2>&1 && echo "[stock] parked on vadd xclbin"; }
trap park EXIT
PA="--match $PM --mismatch $PX --open $PO --extend $PG"
run() {  # tag T reps extra...
  local tag=$1 T=$2; shift 2; local t0=$(date +%s.%N)
  HOST_CU_TIMES=1 $HOST --xclbin $XCL --bdf $BDF --pairs $W/data_$T/pairs.txt --out $W/$T.$tag.kernel.txt --nk $NK $PA \
    --mode evloop --pin 2 --inflight 64 "$@" > $W/host_${tag}_$T.json 2> $W/${tag}_$T.cutimes.txt \
    || { echo "[stock] host FAILED ($tag $T):"; tail -5 $W/${tag}_$T.cutimes.txt; return 4; }
  echo "$t0 $(date +%s.%N)" > $W/${tag}_$T.epoch
  echo "[stock] $tag $T: $(python3 -c "import json;h=json.load(open('$W/host_${tag}_$T.json'));print({k:h.get(k) for k in ('aligns_per_s_kernel','gcups_kernel','aligns_per_s_e2e','sustain_aligns_per_s','kernel_median_s')})")"
}
for s in $SETS; do IFS=: read -r K N S <<< "$s"; T=${K}_n${N}_s${S}
  if [ $K = full ]; then
    run tput $T --reps ${TREPS:-11}; mv $W/$T.tput.kernel.txt $W/$T.kernel.txt
    if [ "${PWR_S:-30}" -gt 0 ]; then run pwr $T --reps 1 --duration ${PWR_S:-30} --idle-wait 10
      cmp -s $W/$T.pwr.kernel.txt $W/$T.kernel.txt && echo "[stock] pwr $T output byte-identical to tput" || echo "[stock] pwr $T output DIFFERS from tput"
      rm -f $W/$T.pwr.kernel.txt; fi
  else run corr $T --reps 1; mv $W/$T.corr.kernel.txt $W/$T.kernel.txt; fi
done
xbutil examine -d $BDF -r electrical thermal > $R/xbutil_post_run.txt 2>&1 || true
park; trap - EXIT
echo "[stock] guard peak: $(awk 'NR>1 && $2+0>0 {if($2>p)p=$2; if($3>i)i=$3; if($4>t)t=$4} END{printf "%.1f W, 12V %.2f A, FPGA %d C", p, i, t}' $R/power_guard.csv)"
grep -q GUARD_TRIP $R/power_guard.csv && { echo "[stock] GUARD TRIPPED"; exit 6; }
echo "[stock] REMOTE_DONE $(date +%T)"
