#!/usr/bin/env bash
# Diagnostic: stop the link before synthesis and keep the Vivado project, to see how the kernel clock is configured.
set +u
SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$SELF")"
RTL="$ROOT/sys"
A="$ROOT/ana2"
mkdir -p "$A"
source "$RTL/env.sh" >/dev/null 2>&1
source "$SELF/mover_env.sh" >/dev/null 2>&1
XO_MM2S="$HOME/src3/mover/build/mm2s_lean/nw_mm2s.xo"
XO_S2MM="$HOME/src3/mover/build/s2mm_lean/nw_s2mm.xo"
if [ ! -f "$A/pack/nw_kernel.xo" ]; then
  rm -rf "$A/pack"; mkdir -p "$A/pack"; cd "$A/pack"
  cp $RTL/nw_pe.v $RTL/nw_chain.v $RTL/nw_array3.v $RTL/nw_unit.v $RTL/nw_wcap.v $RTL/nw_top.v $RTL/nw_axis.v $RTL/kernel.xml $RTL/pack_kernel.tcl .
  sed "s/parameter NA = 90,/parameter NA = 2,/" $RTL/nw_kernel.v > nw_kernel.v
  vivado -mode batch -source pack_kernel.tcl -log pack.log -journal pack.jou > /dev/null 2>&1
fi
run() {  # name, extra args
  N="$1"; shift
  rm -rf "$A/$N"; mkdir -p "$A/$N"; cd "$A/$N"
  v++ -l -t hw --platform "$PLATFORM" --config "$SELF/link.cfg" --to_step vpl.config_hw_runs --save-temps "$@" -o x.xclbin "$XO_MM2S" "$XO_S2MM" "$A/pack/nw_kernel.xo" > v.log 2>&1
  echo "$N done: $(tail -n 1 v.log | cut -c1-100)"
}
run k300 --kernel_frequency 300
run k333 --kernel_frequency 333
run d333 --clock.default_freqhz 333333333
