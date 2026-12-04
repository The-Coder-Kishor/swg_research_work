#!/bin/bash
# Build the XRT host for the two-piece affine kernel (dphls_tp, global_two_piece_affine) on node08 (XRT libs only
# there). LONG_TILE only. One binary serves bin/sep/r39 builds (runtime --packed).
# Usage: scripts/build_host_tp.sh <NB> <LEN>   ->  host/bin/host_tp_nb<NB>_L<LEN>_lt
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_tp_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DLONG_TILE \
  -I/opt/xilinx/xrt/include -I$REPO/dphls_tp/include $REPO/host/host_tp.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib && mv $OUT.tmp $OUT"
echo $OUT
