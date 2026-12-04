#!/bin/bash
# Build the XRT host for the LP-affine kernel (host/host_kern_lp_overlap.cpp: event-loop issue + Z-overflow CPU
# fallback overlapped with the kernel, host/affine_fallback.h) on node08 (as scripts/build_host_kern.sh). LONG_TILE only.
# Usage: scripts/build_host_kern_lp_overlap.sh <NB> <LEN>  ->  host/bin/host_galp_ovl_nb<NB>_L<LEN>_lt
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_galp_ovl_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -Wall -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE -DKERN_AFFINE \
  -I/opt/xilinx/xrt/include -I$REPO/host $REPO/host/host_kern_lp_overlap.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib && mv $OUT.tmp $OUT"
echo $OUT
