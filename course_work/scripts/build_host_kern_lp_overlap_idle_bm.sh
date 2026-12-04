#!/bin/bash
# Build host/host_kern_lp_overlap_idle.cpp (host_kern_lp_overlap.cpp + --idle-wait) for LONG_TILE affine builds.
# Compiles on the node it runs on (node06 has XRT 2.14.384, the same as node08); no ssh (as scripts/build_host_gl_evloop.sh).
# Usage: scripts/build_host_kern_lp_overlap_idle_bm.sh <NB> <LEN>  ->  host/bin/host_galp_ovl_idle_bm_nb<NB>_L<LEN>_lt (FAST_IO block-major input)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_galp_ovl_idle_bm_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
g++ -O2 -Wall -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE -DKERN_AFFINE -DFAST_IO_BLOCKMAJOR \
  -I/opt/xilinx/xrt/include -I$REPO/host $REPO/host/host_kern_lp_overlap_idle.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
