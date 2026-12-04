#!/bin/bash
# Build host/host_kern_lp_overlap_idle_kb.cpp (FAST_KB affine host, --kb K; notes/swg_fast/NOTES.md) for LONG_TILE FAST_IO
# block-major affine/local-affine FAST_KB builds (dphls_swg_fast). Compile on node06/node08 (XRT 2.14).
# Usage: scripts/build_host_kern_lp_overlap_idle_kb.sh <NB> <LEN>  ->  host/bin/host_galp_ovl_idle_kb_nb<NB>_L<LEN>_lt
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_galp_ovl_idle_kb_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
g++ -O2 -Wall -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE -DKERN_AFFINE -DFAST_IO_BLOCKMAJOR -DFAST_KB \
  -I/opt/xilinx/xrt/include -I$REPO/host $REPO/host/host_kern_lp_overlap_idle_kb.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
