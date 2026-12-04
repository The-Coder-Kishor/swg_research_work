#!/bin/bash
# Build the E7 host on node08. Usage: scripts/build_host_e7.sh <NB> <LEN> <PE> <scheme 1|2>
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; PE=$3; S=$4; mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DPE_NUM=$PE -DTB_SCHEME=$S -DTYPE_FRAC_BITS=4 \
  -I/opt/xilinx/xrt/include -I$REPO/host $REPO/host/host_tbhbm.cpp -o $REPO/host/bin/host_tbhbm_nb${NB}_L${L}_pe${PE}_s${S} \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib"
echo $REPO/host/bin/host_tbhbm_nb${NB}_L${L}_pe${PE}_s${S}
