#!/usr/bin/env bash
# usage: ./run_sysim.sh <vecfile> [stall] [NA]
set +u
cd "$(dirname "$0")"
source ./env.sh >/dev/null 2>&1
VEC="${1:?vec}"; ST="${2:-}"; NA="${3:-4}"
D="sim_$(basename "$VEC" .txt)${ST:+_stall}_a$NA"
rm -rf "$D"; mkdir -p "$D"; cd "$D"
xvlog ../nw_pe.v ../nw_chain.v ../nw_array3.v ../nw_unit.v ../nw_wcap.v ../nw_top.v ../tb_nw_top.v > xvlog.log 2>&1 || { grep -E "ERROR" xvlog.log | head; exit 1; }
xelab tb_nw_top -generic_top P=25 -generic_top NA=$NA -generic_top MAXN=256 -generic_top MAXS=8 -generic_top NPMAX=256 -s sim -debug off > xelab.log 2>&1 || { grep -E "ERROR" xelab.log | head; exit 1; }
PA="-testplusarg vec=$(readlink -f ../$VEC)"
[ -n "$ST" ] && PA="$PA -testplusarg stall"
xsim sim -runall $PA > xsim.log 2>&1
grep -E "RTL top|throughput|PASS|FAIL|differs|score|want" xsim.log | head -12
