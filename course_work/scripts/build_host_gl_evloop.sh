#!/bin/bash
# Build host/host_gl_fast_evloop.cpp (single-event-loop global-linear host) for LONG_TILE builds.
# Compiles on the node it runs on (needs /opt/xilinx/xrt; node06 has XRT 2.14.384, the same as node08); no ssh.
# Usage (inside a small sbatch job): scripts/build_host_gl_evloop.sh <NB> <LEN> <fio|noio>
#   fio  -> host/bin/host_gl_fast_evloop_nb<NB>_L<LEN>_lt  (-DFAST_IO: dphls_fast FAST_IO builds, replaces host_gl_fast)
#   noio -> host/bin/host_gl_evloop_nb<NB>_L<LEN>_lt       (stock/pre-cut builds, replaces host_gl)
# e.g. sbatch -w node06 -c1 --mem=2G --time=20 scripts/submit.sh bash scripts/build_host_gl_evloop.sh 4 2048 fio
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; IO=$3
case $IO in
  fio) OUT=$REPO/host/bin/host_gl_fast_evloop_nb${NB}_L${L}_lt; XD=-DFAST_IO ;;
  noio) OUT=$REPO/host/bin/host_gl_evloop_nb${NB}_L${L}_lt; XD= ;;
  *) echo "io must be fio|noio"; exit 2 ;;
esac
mkdir -p $REPO/host/bin
g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE $XD \
  -I/opt/xilinx/xrt/include $REPO/host/host_gl_fast_evloop.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
