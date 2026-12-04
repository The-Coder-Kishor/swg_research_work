#!/bin/bash
# Build the XRT host for the follow-up kernels on node08 (XRT libs only there). LONG_TILE only (integer 16-bit scores,
# int32 lengths/coords), which is what every sl_/ga_ hardware build uses.
# Usage: scripts/build_host_kern.sh <sl|ga> <NB> <LEN>   ->  host/bin/host_<sl|ga>_nb<NB>_L<LEN>_lt
#   sl = local_linear (Smith-Waterman, Penalties{mismatch,match,gap}); ga = global_affine (-DKERN_AFFINE, 5 penalties)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
K=$1; NB=$2; L=$3
case $K in sl) KD="";; ga) KD="-DKERN_AFFINE";; *) echo "kernel must be sl|ga"; exit 2;; esac
OUT=$REPO/host/bin/host_${K}_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE $KD \
  -I/opt/xilinx/xrt/include $REPO/host/host_kern.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib && mv $OUT.tmp $OUT"
echo $OUT
