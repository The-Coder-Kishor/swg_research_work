#!/bin/bash
# notes/swg_lfix: fixed-scoring SWG-long host = scripts/build_host_kern_lp_overlap_idle_kb.sh (host_galp_ovl_idle_kb) with
# -DSWG_FIXED_SC -DSWG_FM/FX/FO/FE: refuses (exit 2, before reading pairs or opening the device) any scoring other than the
# bitstream's. Never overwrites the stock host. Compile where XRT is installed (sbatch on node06, or node08).
# Usage: notes/swg_lfix/build_host_lfix.sh <NB> <LEN> <match> <mismatch> <open> <extend>
#   -> host/bin/host_galp_ovl_idle_kb_lfix_nb<NB>_L<LEN>_p<m>_<x>_<o>_<e>
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
NB=$1; L=$2; FM=$3; FX=$4; FO=$5; FE=$6
[ -n "$FE" ] || { echo "usage: $0 <NB> <LEN> <match> <mismatch> <open> <extend>"; exit 2; }
OUT=$REPO/host/bin/host_galp_ovl_idle_kb_lfix_nb${NB}_L${L}_p${FM}_${FX}_${FO}_${FE}
g++ -O2 -Wall -std=c++17 -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DN_BLOCKS=$NB -DTYPE_FRAC_BITS=0 -DLONG_TILE -DKERN_AFFINE -DFAST_IO_BLOCKMAJOR -DFAST_KB \
  -DSWG_FIXED_SC -DSWG_FM=$FM -DSWG_FX=$FX -DSWG_FO=$FO -DSWG_FE=$FE \
  -I/opt/xilinx/xrt/include -I$REPO/host $REPO/host/host_kern_lp_overlap_idle_kb.cpp -o $OUT.tmp \
  -L/opt/xilinx/xrt/lib -lxrt_coreutil -pthread -Wl,-rpath,/opt/xilinx/xrt/lib
mv $OUT.tmp $OUT
echo $OUT
# refusal check (no device needed: the refusal precedes the pairs and the device)
set +e
$OUT --match $FM --mismatch $FX --open $FO --extend $((FE - 1)) --pairs /nonexistent; echo "refusal check (other extend): rc=$?"
$OUT --match $FM --mismatch $FX --open $FO --extend $FE --pairs /nonexistent; echo "accept check (own scoring, missing pairs -> rc 2 'cannot open'): rc=$?"
