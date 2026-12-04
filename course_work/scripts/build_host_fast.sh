#!/bin/bash
# build_host_fast.sh: build_host.sh for host/host_gl_fast.cpp (dphls_fast -DFAST_IO builds: block-major inputs).
# Build the XRT host on node08 (XRT libs only run there). Usage: scripts/build_host_fast.sh <NB> <LEN> [frac_bits=4] [suffix] [extra -D...]
#   LONG_TILE FAST_IO builds: scripts/build_host_fast.sh NB L 0 _lt -DLONG_TILE   (-DFAST_IO is always added)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; FB=${3:-4}; SUF=${4:-}; shift 4 2>/dev/null || shift $#; XD="$*"
mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=$FB -DFAST_IO $XD \
  -I/opt/xilinx/xrt/include $REPO/host/host_gl_fast.cpp -o $REPO/host/bin/host_gl_fast_nb${NB}_L${L}${SUF} \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib"
echo $REPO/host/bin/host_gl_fast_nb${NB}_L${L}${SUF}
