#!/bin/bash
# build_host_gl_evloop_kb_lt.sh (2026-11-10, ioov): host/host_gl_fast_evloop.cpp for LONG_TILE FAST_IO FAST_KB builds
# (L2048 I/O-overlap work, notes/ioov/). Same flags as build_host_gl_evloop.sh fio plus -DFAST_KB (--kb K).
# Usage (inside a small sbatch job on node06): scripts/build_host_gl_evloop_kb_lt.sh <NB> <LEN>
#   -> host/bin/host_gl_fast_evloop_kb_nb<NB>_L<LEN>_lt
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_gl_fast_evloop_kb_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE -DFAST_IO -DFAST_KB \
  -I/opt/xilinx/xrt/include $REPO/host/host_gl_fast_evloop.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
