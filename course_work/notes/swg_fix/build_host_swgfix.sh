#!/bin/bash
# notes/swg_fix (2026-11-30): copy of notes/swg_short/build_host_swgs.sh for dphls_swg_fix (fixed-scoring SWG-short).
# Host = ours (host/host_la_evloop_short.cpp, admission rule from dphls_swg_fix/include/swgshort.h) built with
# -DSWG_FIXED_SC -DSWG_FM.. : it refuses (exit 2, before the device) any scoring other than the bitstream's.
# Usage: notes/swg_fix/build_host_swgfix.sh <NB> <LEN> <match> <mismatch> <open> <extend>
#   -> host/bin/host_la_evloop_kb_swgfix_nb<NB>_L<LEN>_p<m>_<x>_<o>_<e>   (e.g. _p2_-3_-2_-1)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; FM=$3; FX=$4; FO=$5; FE=$6
[ -n "$FE" ] || { echo "usage: $0 <NB> <LEN> <match> <mismatch> <open> <extend>"; exit 2; }
OUT=$REPO/host/bin/host_la_evloop_kb_swgfix_nb${NB}_L${L}_p${FM}_${FX}_${FO}_${FE}
g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=4 -DFAST_IO -DFAST_KB \
  -DSWG_FIXED_SC -DSWG_FM=$FM -DSWG_FX=$FX -DSWG_FO=$FO -DSWG_FE=$FE \
  -I$REPO/dphls_swg_fix/include -I/opt/xilinx/xrt/include $REPO/host/host_la_evloop_short.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
