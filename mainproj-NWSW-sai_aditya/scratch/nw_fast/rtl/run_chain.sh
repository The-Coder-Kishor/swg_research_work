#!/usr/bin/env bash
# usage: ./run_chain.sh <variant dir> <period> [P]   (synth+route chain OOC, plus chain simulation)
set +u
cd "$(dirname "$0")"
V="${1:?variant}"; T="${2:?period}"; P="${3:-25}"
source ./env.sh >/dev/null 2>&1
D="run_${V}_t${T}_p${P}"
rm -rf "$D"; mkdir -p "$D"; cd "$D"
cp ../../$V/*.v . ; cp ../synth_chain.tcl . ; cp ../../$V/vectors.txt . 2>/dev/null || cp ../vectors.txt .
( xvlog nw_pe.v nw_chain.v tb_nw_chain.v && xelab tb_nw_chain -generic_top P=$P -generic_top MAXN=4096 -generic_top AW=12 -s simp -debug off && xsim simp -runall ) > sim.log 2>&1
grep -E "PASS|FAIL|mismatch|error" sim.log | head -5
vivado -mode batch -source synth_chain.tcl -tclargs $P $T > viv.log 2>&1
grep -E "^\s+-?[0-9.]+\s+-?[0-9.]+\s+[0-9]+\s+[0-9]+" timing_route.rpt | head -1
grep -E "CLB LUTs|CLB Registers" util_route.rpt | head -2
grep -E "Logic Levels" worst30.rpt | awk '{print $4}' | sort | uniq -c | tr "\n" " "; echo
