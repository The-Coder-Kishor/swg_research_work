#!/usr/bin/env bash
# usage: ./run_sim.sh <uram|bram> <vecfile> [stall]
set +u
cd "$(dirname "$0")"
source ./env.sh >/dev/null 2>&1
V="${1:?uram|bram}"; VEC="${2:?vec}"; ST="${3:-}"
D="sim_${V}_$(basename "$VEC" .txt)${ST:+_stall}"
rm -rf "$D"; mkdir -p "$D"; cd "$D"
DEF=""; [ "$V" = bram ] && DEF="-d SW_MEM_BRAM"
xvlog $DEF ../sw_pe.v ../sw_chain.v ../sw_array.v ../sw_unit.v ../nw_wcap.v ../sw_top.v ../tb_sw_top.v > xvlog.log 2>&1 || { tail -20 xvlog.log; exit 1; }
xelab tb_sw_top -s sim -debug off > xelab.log 2>&1 || { tail -20 xelab.log; exit 1; }
PA="-testplusarg vec=$(readlink -f ../../test/$(basename $VEC))"
[ -n "$ST" ] && PA="$PA -testplusarg stall"
xsim sim -runall $PA > xsim.log 2>&1
grep -E "SW RTL|throughput|PASS|FAIL|differs|want" xsim.log | head -20
