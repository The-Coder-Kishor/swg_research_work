#!/bin/bash
# Build the XRT host on node08 (XRT libs only run there). Usage: scripts/build_host.sh <NB> <LEN> [frac_bits=4] [suffix] [extra -D...]
#   LONG_TILE builds: scripts/build_host.sh NB L 0 _lt -DLONG_TILE (int32 lengths/coords, integer scores)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; FB=${3:-4}; SUF=${4:-}; shift 4 2>/dev/null || shift $#; XD="$*"
mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=$FB $XD \
  -I/opt/xilinx/xrt/include $REPO/host/host_gl.cpp -o $REPO/host/bin/host_gl_nb${NB}_L${L}${SUF} \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib"
echo $REPO/host/bin/host_gl_nb${NB}_L${L}${SUF}
