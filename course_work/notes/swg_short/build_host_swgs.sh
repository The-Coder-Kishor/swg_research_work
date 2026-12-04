#!/bin/bash
# notes/swg_short: build host/host_la_evloop_short.cpp (KB local-affine host + SWG-short admission check).
# Usage: notes/swg_short/build_host_swgs.sh <NB> <LEN> -> host/bin/host_la_evloop_kb_swgs_nb<NB>_L<LEN>
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_la_evloop_kb_swgs_nb${NB}_L${L}
g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=4 -DFAST_IO -DFAST_KB \
  -I$REPO/dphls_swg_short/include -I/opt/xilinx/xrt/include $REPO/host/host_la_evloop_short.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
