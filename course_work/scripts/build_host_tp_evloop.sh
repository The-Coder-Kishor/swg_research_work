#!/bin/bash
# Build the single-event-loop XRT host for the two-piece affine kernel (host/host_tp_evloop.cpp) on node08 (XRT libs
# only there). LONG_TILE only. Usage: scripts/build_host_tp_evloop.sh <NB> <LEN> -> host/bin/host_tp_evloop_nb<NB>_L<LEN>_lt
# Run it inside an sbatch job: sbatch -c1 --mem=1G --time=20 scripts/submit.sh bash scripts/build_host_tp_evloop.sh 1 2048
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2
OUT=$REPO/host/bin/host_tp_evloop_nb${NB}_L${L}_lt
mkdir -p $REPO/host/bin
ssh node08 "g++ -O2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DLONG_TILE \
  -I/opt/xilinx/xrt/include -I$REPO/dphls_tp/include $REPO/host/host_tp_evloop.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib && mv $OUT.tmp $OUT"
echo $OUT
