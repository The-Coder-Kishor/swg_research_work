#!/bin/bash
# csim of dphls_swg_short vs the swg_ref oracle (tie rule min (i, j) at --pe = L; compare --ignore-score: the max cell
# is checked through tb_i / tb_j). Usage: csim_swgs.sh <PE> <NB> <L> <npairs> <seed> <kind> <kbmax> [extra -D]
# Env: SC="match mismatch open extend" (default 2 -3 -2 -1), OUTROOT, SHORT_JITTER / SHORT_SLOWWALK / SHORT_BUBBLE / SHORT_CYCLES.
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
PE=$1; NB=$2; L=$3; N=$4; SEED=$5; KIND=$6; KBM=$7; shift 7; EXTRA="$*"
PY=${PY:-$HOME/programs/miniconda/bin/python3}
D=$REPO/${TREE:-dphls_swg_short3}
SC=${SC:-2 -3 -2 -1}; read SM SX SO SE <<< "$SC"; SCT=$( [ "$SC" = "2 -3 -2 -1" ] && echo "" || echo "_sc$(echo $SC | tr ' -' '_m')" )
TAG=swgs_pe${PE}_nb${NB}_L${L}_${KIND}_n${N}_s${SEED}_kb${KBM}${SCT}$(echo "$EXTRA" | tr -c 'A-Za-z0-9=' '_')
W=${OUTROOT:-$REPO/notes/swg_short3/csimk}/$TAG; mkdir -p $W
DS=$REPO/results/fast/csim/_data/swgs_pe${PE}_L${L}_${KIND}_n${N}_s${SEED}${SCT}; mkdir -p $DS
g++ -O2 -std=c++14 -w -DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI \
  -DFAST_IO -DFAST_KB -DFAST_KB_MAX=$KBM -DFAST_TBOUT=3 $EXTRA \
  -I$D/kernels/local_affine -I$D/include -I/home/Xilinx/2025.1/Vitis/include \
  $D/tb/tb_local_affine.cpp $D/src/short_top.cpp -o $W/tb
if mkdir $DS/.lock 2>/dev/null; then
  [ -s $DS/oracle.txt ] || { $PY $REPO/tools/swg_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o $DS/pairs.txt.tmp && mv $DS/pairs.txt.tmp $DS/pairs.txt
    $PY $REPO/tools/swg_ref.py oracle $DS/pairs.txt -o $DS/oracle.txt.tmp --pe $PE --maxlen $L --int-bits 12 --match $SM --mismatch $SX --open $SO --extend $SE > $DS/stats.txt && mv $DS/oracle.txt.tmp $DS/oracle.txt; }
  rmdir $DS/.lock
else
  while [ ! -s $DS/oracle.txt ]; do sleep 5; done
fi
$W/tb $DS/pairs.txt $W/kernel.txt $SM $SX $SO $SE > $W/tb.log 2>&1 || true
{ echo "tag=$TAG tree=$D"; grep -E "SHORT_CSIM|TB done|SWGS_REFUSED" $W/tb.log | tail -3; grep -c -E "LEFTOVER|STORE_LATE|HANG|SWGS_DROP" $W/tb.log | sed 's/^/flags=/';
  echo "oracle: $(cat $DS/stats.txt)"; $PY $REPO/tools/swg_ref.py compare $DS/oracle.txt $W/kernel.txt --ignore-score; } > $W/compare.txt 2>&1 || true
cat $W/compare.txt; rm -f $W/tb
