#!/bin/bash
# csim + csynth + RTL cosim of dphls_short2 vs the oracle (inside sbatch).
# Usage: cosim_short.sh <PE> <NB> <L> <npairs> <seed> <kind> <kbmax> [extra -D]
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
PE=$1; NB=$2; L=$3; N=$4; SEED=$5; KIND=$6; KBM=$7; shift 7; XDEF="$*"
PY=$HOME/programs/miniconda/bin/python3
NAME=cosim_short_pe${PE}_nb${NB}_L${L}_${KIND}_n${N}_s${SEED}_kb${KBM}
W=/scratch/$USER/tpack/${NAME}_${SLURM_JOB_ID:-x}; rm -rf $W; mkdir -p $W; cd $W
cp -r $REPO/dphls_short2 src; D=$W/src
if [ -n "${PAIRS:-}" ]; then cp $PAIRS $W/pairs.txt; else $PY $REPO/tools/nw_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o $W/pairs.txt; fi  # PAIRS=<file>: custom dataset
$PY $REPO/tools/nw_ref.py oracle $W/pairs.txt -o $W/oracle.txt
CF="-DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI -DFAST_IO -DFAST_KB -DFAST_KB_MAX=$KBM -DFAST_TBOUT=3 -DFAST_DIFF $XDEF -I$D/kernels/global_linear -I$D/include"
cat > run.tcl <<TCL
open_project -reset prj
set_top seq_align_multiple_static
add_files $D/src/short_top.cpp -cflags "$CF"
add_files -tb $D/tb/tb_global_linear.cpp -cflags "$CF"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period 3.333 -name default
csim_design -argv "$W/pairs.txt $W/csim_out.txt"
csynth_design
cosim_design -argv "$W/pairs.txt $W/cosim_out.txt" -rtl verilog
exit
TCL
vitis-run --mode hls --tcl run.tcl > hls.log 2>&1 || true
OUT=$REPO/notes/short2/cosim; mkdir -p $OUT
{ grep -E "ERROR|Cosim|TB done|deadlock|DEADLOCK" hls.log | tail -12
  echo "csim:";  $PY $REPO/tools/nw_ref.py compare $W/oracle.txt $W/csim_out.txt | head -3 || true
  echo "cosim:"; $PY $REPO/tools/nw_ref.py compare $W/oracle.txt $W/cosim_out.txt | head -3 || true
  find $W/prj -name "*cosim.rpt" -exec cat {} \; ; } > $OUT/$NAME.txt 2>&1
cp hls.log $OUT/$NAME.hls.log
find $W/prj -name "*FillProc*verbose.sched.rpt" -exec cp {} $OUT/ \; 2>/dev/null || true
cat $OUT/$NAME.txt
rm -rf $W
