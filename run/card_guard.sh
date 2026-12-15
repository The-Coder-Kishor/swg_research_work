#!/bin/bash
# Runs ON node08 beside a card run: samples the U50 every ~0.5 s and stops the host program before the card's own
# critical power/temperature protection fires (that protection stops the kernel clocks and latches until a root
# management reset, see tools/hbp/NOTES.md). Usage: card_guard.sh <bdf> <csv> &   (stop it with kill)
# On a trip: kill the host, then load SAFE_XCLBIN (default builds/vadd/vadd.xclbin) to stop the CUs, and exit.
# Env: PMAX (W, default 66 = PCIe slot 12 V budget 5.5 A), I12MAX (A, 5.2), TMAX (FPGA C, 85), VINTMAX (VCCINT A, 45:
# every card run with a sampled VCCINT peak >= 45.5 A crashed with a firewall trip, every run <= 44.4 A ran; RUNS.md G2a). HOSTPAT: what to kill.
BDF=${1:?bdf}; CSV=${2:?csv}; PMAX=${PMAX:-66}; I12MAX=${I12MAX:-5.2}; TMAX=${TMAX:-85}; VINTMAX=${VINTMAX:-45}; HOSTPAT=${HOSTPAT:-/run/host_nb|vadd_host}
SAFE_XCLBIN=${SAFE_XCLBIN:-$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)/builds/vadd/vadd.xclbin}
echo "t_s power_w i12_a fpga_c vccint_a vccint_v" > $CSV
while :; do
  o=$(xbutil examine -d $BDF -r electrical thermal 2>/dev/null)
  p=$(awk '/^  Power  /{print $3}' <<< "$o"); i=$(awk '/12 Volts PCI Express/{print $(NF-1)}' <<< "$o")
  t=$(awk '/^  FPGA  /{print $3}' <<< "$o"); v=$(awk '/Internal FPGA Vcc  /{print $(NF-1)}' <<< "$o"); vv=$(awk '/Internal FPGA Vcc  /{print $(NF-3)}' <<< "$o")
  echo "$(date +%s.%N | cut -c1-14) $p $i $t $v $vv" >> $CSV
  if awk -v p="${p:-0}" -v i="${i:-0}" -v t="${t:-0}" -v v="${v:-0}" -v P=$PMAX -v I=$I12MAX -v T=$TMAX -v V=$VINTMAX 'BEGIN{exit !(p>P || i>I || t>T || v>V)}'; then
    echo "GUARD_TRIP power=$p W i12=$i A fpga=$t C vccint=$v A (limits $PMAX W / $I12MAX A / $TMAX C / $VINTMAX A) $(date -Is)" | tee -a $CSV >&2
    trap '' TERM HUP   # card_remote kills the guard when the host exits: finish the reload first (2026-12-15 G2: no reload, CUs kept running at 61 W)
    pkill -f "$HOSTPAT"; sleep 2; pkill -9 -f "$HOSTPAT"
    # killing the host does NOT stop running CUs (seen 2026-12-04: 57 W / 76 C with no host until reprogrammed):
    # load the low-power vadd xclbin, which replaces the dynamic region and stops every CU
    [ -s "${SAFE_XCLBIN:-}" ] && xbutil program -d $BDF -u $SAFE_XCLBIN 2>&1 | tail -1 | sed 's/^/GUARD_RELOAD /' | tee -a $CSV >&2
    exit 9
  fi
  sleep 0.3
done
