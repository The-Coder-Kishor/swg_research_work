#!/bin/bash
# build_host_gl_io.sh (2026-11-30, notes/pcie_io): host/host_gl_io_evloop.cpp (FAST_IO + FAST_KB NW-short host with
# serial / overlapped / conversion-inside e2e). PK_IN / PK_OUT (0|1) must match the xclbin (dphls_short4_clk: 0 0,
# dphls_short4_io: 1 1). Usage: scripts/build_host_gl_io.sh <NB> <LEN> <PK_IN> <PK_OUT>
#   -> host/bin/host_gl_io_evloop_nb<NB>_L<LEN>_pk<PK_IN><PK_OUT>
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; PI=$3; PO=$4
OUT=$REPO/host/bin/host_gl_io_evloop_nb${NB}_L${L}_pk${PI}${PO}
mkdir -p $REPO/host/bin
g++ -O2 -mbmi2 -std=c++17 -Wall -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=4 -DFAST_IO -DFAST_KB \
  -DPK_IN=$PI -DPK_OUT=$PO -I$REPO/dphls_short4_io/include -I/opt/xilinx/xrt/include $REPO/host/host_gl_io_evloop.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
