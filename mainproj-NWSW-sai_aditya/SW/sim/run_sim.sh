#!/usr/bin/env bash
# usage: [NA=<arrays, default 4>] [NPMAX=<pairs checked, default 128>] ./run_sim.sh <uram|bram> <vecfile> [stall|hstall]
# repo layout: RTL in ../rtl, testbench in this folder, vectors in ../test (the run folder is created here)
set +u
cd "$(dirname "$0")"
source ../rtl/env.sh >/dev/null 2>&1
V="${1:?uram|bram}"; VEC="${2:?vec}"; ST="${3:-}"
NAV="${NA:-4}"
D="sim_${V}_$(basename "$VEC" .txt)_na${NAV}${NPMAX:+_np$NPMAX}${NBRAM:+_nb$NBRAM}${ST:+_$ST}"
rm -rf "$D"; mkdir -p "$D"; cd "$D"
DEF=""; [ "$V" = bram ] && DEF="-d SW_MEM_BRAM"
xvlog $DEF ../../rtl/sw_pe.v ../../rtl/sw_chain.v ../../rtl/sw_array.v ../../rtl/sw_unit.v ../../rtl/nw_wcap.v ../../rtl/sw_top.v ../tb_sw_top.v > xvlog.log 2>&1 || { tail -30 xvlog.log; exit 1; }
xelab tb_sw_top -s sim -debug off -generic_top "NA=$NAV" -generic_top "NBRAM=${NBRAM:-0}" -generic_top "NPMAX=${NPMAX:-128}" > xelab.log 2>&1 || { tail -30 xelab.log; exit 1; }
VF=$(readlink -f ../../test/$(basename $VEC)); [ -f "$VF" ] || { echo "missing $VF: run ../test/make_vectors.sh first"; exit 1; }
PA="-testplusarg vec=$VF"
[ -n "$ST" ] && PA="$PA -testplusarg $ST"
xsim sim -runall $PA > xsim.log 2>&1
echo "== $D"
grep -E "SW RTL|throughput|PASS|FAIL|differs|want|TB " xsim.log | head -20
