#!/usr/bin/env bash
set -u
SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$SELF")"
RTL="$ROOT/rtl"
NA="${1:?NA}"
FREQ="${2:-300}"
TAG="${TAG:-}"
OUT="$ROOT/out/nw${NA}_f${FREQ}${TAG}"
PACKD="$RTL/pack_nw${NA}_f${FREQ}${TAG}"
BUILD="$SELF/build/hw_nw${NA}_f${FREQ}${TAG}"
XO_MM2S="$HOME/uram/nw13/mover/build/mm2s_256o32/nw_mm2s.xo"
XO_S2MM="$HOME/uram/nw13/mover/build/s2mm_o32/nw_s2mm.xo"
mkdir -p "$OUT"
set +u
source "$RTL/env.sh" > /dev/null 2>&1
source "$SELF/mover_env.sh" > /dev/null 2>&1
set -u
export TMPDIR="$OUT/.tmp"
mkdir -p "$TMPDIR"
for f in "$XO_MM2S" "$XO_S2MM"; do [ -f "$f" ] || { echo "missing $f"; exit 1; }; done
rm -rf "$PACKD"
mkdir -p "$PACKD"
cd "$PACKD"
cp ../nw_pe.v ../nw_chain.v ../nw_array.v ../sw_unit.v ../nw_wcap.v ../sw_top.v ../sw_axis.v ../kernel.xml ../pack_kernel.tcl .
sed -e "s/parameter NA = 90,/parameter NA = $NA,/" -e "s/parameter NBRAM = 0/parameter NBRAM = ${NBRAM:-0}/" ../sw_kernel.v > sw_kernel.v
grep -E "parameter (P|NA|MAXN|MAXS|NBRAM) " sw_kernel.v
vivado -mode batch -source pack_kernel.tcl -log pack.log -journal pack.jou
[ -f sw_kernel.xo ] || { echo "PACK FAILED"; cp pack.log "$OUT/"; exit 1; }
mkdir -p "$BUILD"
cd "$BUILD"
export NWDIAG="$OUT/diag"
mkdir -p "$NWDIAG"
t0=$SECONDS
v++ -l -t hw --platform "$PLATFORM" --config "$SELF/link.cfg" --kernel_frequency "$FREQ" --vivado.prop run.impl_1.STEPS.ROUTE_DESIGN.TCL.POST=$SELF/post_route.tcl ${VPP_EXTRA:-} -o sw.xclbin "$XO_MM2S" "$XO_S2MM" "$PACKD/sw_kernel.xo"
RC=$?
echo "link_exit: $RC" > "$OUT/summary.txt"
echo "link_s: $((SECONDS - t0))" >> "$OUT/summary.txt"
echo "NA: $NA" >> "$OUT/summary.txt"
echo "freq_mhz: $FREQ" >> "$OUT/summary.txt"
[ -f sw.xclbin ] && cp sw.xclbin "$OUT/nw_a${NA}_f${FREQ}.xclbin"
for name in full_util slr_util kernel_util; do
  f=$(find "$BUILD" -type f \( -name "impl_1_${name}_routed.rpt" -o -name "${name}_routed.rpt" \) 2>/dev/null | head -n1)
  [ -n "$f" ] && cp "$f" "$OUT/${name}_routed.rpt"
done
T=$(find "$BUILD" -type f -name '*timing_summary_routed.rpt' 2>/dev/null | head -n1)
[ -n "$T" ] && cp "$T" "$OUT/timing_summary_routed.rpt"
[ -n "$T" ] && awk '/WNS\(ns\)/ {getline; getline; print "wns_tns_whs: " $1, $2, $5; exit}' "$T" >> "$OUT/summary.txt"
[ -f sw.xclbin ] && xclbinutil --info --input sw.xclbin 2>/dev/null | grep -i -E 'frequency|clock' | head -n 6 >> "$OUT/summary.txt"
D=$(find "$BUILD" -type f -name '*routed.dcp' 2>/dev/null | head -n1)
[ -n "$D" ] && cp "$D" "$OUT/routed.dcp"
cp "$PACKD/pack.log" "$OUT/" 2>/dev/null
cd "$SELF"
find "$BUILD" -type f -print0 2>/dev/null | xargs -0 -r -P 8 -n 200 rm -f 2>/dev/null
rm -rf "$BUILD" "$PACKD" "$SELF/.Xil" "$RTL/.Xil" "$OUT/.tmp" 2>/dev/null
echo "done: $OUT"
