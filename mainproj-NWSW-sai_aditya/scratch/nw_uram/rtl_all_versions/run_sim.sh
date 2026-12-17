#!/usr/bin/env bash
# usage: [NA=<arrays, default 4>] ./run_sim.sh <uram|bram> <vecfile> [stall|hstall]
# vectors are read from ../../test relative to the sim directory (~/uram/test on RCE)
set +u
cd "$(dirname "$0")"
source ./env.sh >/dev/null 2>&1
V="${1:?uram|bram}"; VEC="${2:?vec}"; ST="${3:-}"
NAV="${NA:-4}"
D="sim_${V}_$(basename "$VEC" .txt)_p${P:-25}_wb${WB:-128}_na${NAV}${NPMAX:+_np$NPMAX}${NBRAM:+_nb$NBRAM}${ST:+_$ST}"
rm -rf "$D"; mkdir -p "$D"; cd "$D"
DEF=""; [ "$V" = bram ] && DEF="-d SW_MEM_BRAM"
xvlog $DEF ../nw_pe.v ../nw_chain.v ../nw_array.v ../sw_unit.v ../nw_wcap.v ../sw_top.v ../tb_sw_top.v > xvlog.log 2>&1 || { tail -30 xvlog.log; exit 1; }
xelab tb_sw_top -s sim -debug off -generic_top "NA=$NAV" -generic_top "NBRAM=${NBRAM:-0}" -generic_top "NPMAX=${NPMAX:-128}" -generic_top "WB=${WB:-128}" -generic_top "P=${P:-25}" -generic_top "MAXS=${MAXS:-8}" > xelab.log 2>&1 || { tail -30 xelab.log; exit 1; }
PA="-testplusarg vec=$(readlink -f ../../test/$(basename $VEC))"
[ -n "$ST" ] && PA="$PA -testplusarg $ST"
xsim sim -runall $PA > xsim.log 2>&1
echo "== $D"
grep -E "SW RTL|throughput|PASS|FAIL|differs|want|TB |unit0" xsim.log | head -20
