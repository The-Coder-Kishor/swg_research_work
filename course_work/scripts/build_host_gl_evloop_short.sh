#!/bin/bash
# build_host_gl_evloop_short.sh (2026-10-16): scripts/build_host_gl_evloop.sh for SHORT (non-LONG_TILE) builds, e.g. L256:
# type_t = ap_fixed<16,12> (4 fraction bits), int16 idx. Same source host/host_gl_fast_evloop.cpp, unchanged.
# Usage (inside a small sbatch job on node06): scripts/build_host_gl_evloop_short.sh <NB> <LEN> <fio|noio>
#   fio  -> host/bin/host_gl_fast_evloop_nb<NB>_L<LEN>   noio -> host/bin/host_gl_evloop_nb<NB>_L<LEN>
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; IO=$3
case $IO in
  fio) OUT=$REPO/host/bin/host_gl_fast_evloop_nb${NB}_L${L}; XD=-DFAST_IO ;;
  noio) OUT=$REPO/host/bin/host_gl_evloop_nb${NB}_L${L}; XD= ;;
  *) echo "io must be fio|noio"; exit 2 ;;
esac
mkdir -p $REPO/host/bin
g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=4 $XD \
  -I/opt/xilinx/xrt/include $REPO/host/host_gl_fast_evloop.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
