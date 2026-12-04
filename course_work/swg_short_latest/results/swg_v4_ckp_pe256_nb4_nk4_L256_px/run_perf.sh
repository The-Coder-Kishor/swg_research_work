#!/bin/bash
# Performance + correctness run on the server that has the U50. Needs only XRT, g++ and python3 (numpy, numba).
# Works from an unpacked bundle (dist/<build>/, made by slurm/build.sh) OR from the repo root with a build name:
#   tar xzf <build>.tar.gz && bash <build>/run_perf.sh                 # inside a bundle
#   bash run/run_perf.sh <build_name>                                 # from a repo checkout that has builds/<build_name>
# Env: N (pairs, default 200000), REPS (11), KB (pairs per call per engine, 3125: lever 6, amortises the per-call start / pipeline drain), KBBAL=1 (--kb-balance), BDF, PEN="2 -3 -2 -1", POWER=1, QUICK=1
set -eo pipefail
HERE=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
if [ -f "$HERE/bundle.env" ]; then
  B=$HERE; . $B/bundle.env; NAME=$(basename $B); XCL=$B/$NAME.xclbin; INC=$B/include; TOOLS=$B/tools; HSRC=$B/host_la_evloop_short.cpp
else
  REPO=$(cd "$HERE/.." && pwd); NAME=${1:?usage: run_perf.sh <build_name>}; B=$REPO/builds/$NAME; . <(grep -oE '(DESIGN|NB|NK|PE|L)=[^ ]+' $B/build_params.txt); BP_FIXED=$(grep -oE "FIXED_SC='[^']*'" $B/build_params.txt | cut -d"'" -f2)
  XCL=$B/$NAME.xclbin; INC="$REPO/designs/$DESIGN/include -I$REPO/designs/$DESIGN/kernels/local_affine"; TOOLS=$REPO/tools; HSRC=$REPO/host/host_la_evloop_short.cpp
fi
[ -f "$XCL" ] || { echo "missing xclbin $XCL"; exit 3; }
source ${XRT_ROOT:-/opt/xilinx/xrt}/setup.sh >/dev/null
BDF=${BDF:-$(xbutil examine 2>/dev/null | grep -oE '\[[0-9a-f:.]+\].*u50' | head -1 | grep -oE '[0-9a-f]{4}:[0-9a-f]{2}:[0-9a-f]{2}\.[0-9]')}
BDF=${BDF:-0000:02:00.1}
PY=${PY:-python3}; $PY -c "import numpy, numba" || { echo "need: pip install numpy numba"; exit 3; }
W=${WORK:-$B/run}; mkdir -p $W; cd $W

# 1) host binary (compiled here, against this server's XRT)
HOST=$W/host_nb${NB}_L${L}
[ -x $HOST ] || g++ -O2 -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=4 -DFAST_IO -DFAST_KB \
    -I$INC -I$XILINX_XRT/include $HSRC -o $HOST -L$XILINX_XRT/lib -lxrt_coreutil -pthread -Wl,-rpath,$XILINX_XRT/lib

[ -z "${FIXED_SC:-}" ] && [ -n "${BP_FIXED:-}" ] && FIXED_SC=$BP_FIXED
if [ -n "${FIXED_SC:-}" ]; then [ -n "${PEN:-}" ] && [ "$PEN" != "$FIXED_SC" ] && echo "note: fixed-scoring bitstream, PEN forced to $FIXED_SC"; PEN=$FIXED_SC; fi
PEN=${PEN:-"2 -3 -2 -1"}; read PM PX PO PE_ <<< "$PEN"; PA="--match $PM --mismatch $PX --open $PO --extend $PE_"
# <tag> <kind> <n> <seed> <kb> <reps>
run() { local tag=$1 kind=$2 n=$3 seed=$4 kb=$5 reps=$6 d=$W/data_${kind}_n$3_s$4_p$(echo $PEN | tr ' -' '_m')
  mkdir -p $d
  [ -s $d/pairs.txt ]  || $PY $TOOLS/swg_ref.py gen --kind $kind --n $n --maxlen $L --seed $seed -o $d/pairs.txt
  [ -s $d/oracle.txt ] || $PY $TOOLS/swg_ref.py oracle $d/pairs.txt -o $d/oracle.txt --pe $PE --maxlen $L --int-bits 12 $PA > /dev/null
  [ "${POWER:-0}" = 1 ] && { ( while :; do echo "$(date +%s.%N) $(xbutil examine -d $BDF -r electrical 2>/dev/null | awk '/^  Power  /{print $3}')"; sleep 1; done ) > $tag.power & SP=$!; }
  HOST_CU_TIMES=1 $HOST --xclbin $XCL --bdf $BDF --pairs $d/pairs.txt --out $tag.kernel.txt --nk $NK $PA \
      --kb $kb --reps $reps --inflight 8 --mode evloop --pin 2 ${KBBAL:+--kb-balance} > $tag.json 2> $tag.err || { cat $tag.err; exit 4; }
  [ -n "${SP:-}" ] && { kill $SP; SP=; }
  $PY $TOOLS/swg_ref.py compare $d/oracle.txt $tag.kernel.txt --ignore-score > $tag.compare || true
  $PY - "$tag" "$L" <<'P'
import json, re, sys, os
tag, L = sys.argv[1], int(sys.argv[2]); h = json.load(open(tag + ".json")); c = open(tag + ".compare").read()
m = re.search(r"mismatches=(\d+)", c); mm = int(m.group(1)) if m else -1
drop = sum(1 for l in open(tag + ".kernel.txt") if len(l.split()) > 2 and l.split()[2].lstrip("-").isdigit() and int(l.split()[2]) < 0)
aps = h.get("aligns_per_s_kernel", 0.0); g = aps * L * L / 1e9
pw = [float(l.split()[1]) for l in open(tag + ".power")] if os.path.exists(tag + ".power") else []
pw = [x for x in pw if x > 0]
h.update(mismatches=mm, drop_flags=drop, gcups_kernel=g, tcups_kernel=g / 1000, power_w_mean=(sum(pw)/len(pw) if pw else None))
json.dump(h, open(tag + ".json", "w"), indent=1)
vb, vp = h.get("verify_bad", -1), h.get("verify_passes", 0)
ok = "EXACT" if mm == 0 and drop == 0 and vb == 0 else f"FAIL mismatches={mm} drop={drop} verify_bad={vb}"
print(f"{tag:14s} {ok:10s} {aps:12,.0f} aln/s  {g:8.1f} GCUPS  {g/1000:.3f} TCUPS  every-pass bad {vb}/{vp}" + (f"  {h['power_w_mean']:.1f} W" if pw else ""))
P
}
echo "== $NAME  (DESIGN=$DESIGN engines=$((NB*NK)) PE=$PE L=$L)  card $BDF  pen [$PEN]"
xbutil examine -d $BDF -r platform 2>/dev/null | grep -iE "kernel clk|data clk|KERNEL_CLK" || true
run correct_mix mix  10000 2 64   1
[ "${QUICK:-0}" = 1 ] || { run correct_adv adv 5000 7 64 1; run correct_edge edge 0 32 4 1; run correct_affedge affedge 2000 4 16 1; }
run tput       full ${N:-200000} 3 ${KB:-3125} ${REPS:-11}
echo "results: $W/*.json   headline = tput (full-length ${L}x${L} pairs, kernel time, fill + traceback)"
