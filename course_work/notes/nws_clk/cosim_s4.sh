#!/bin/bash
# notes/nws_clk copy of notes/short4/cosim_s4.sh (default TREE dphls_short4_clk, outputs in notes/nws_clk/cosim/).
# csim + csynth + RTL cosim of dphls_short4 vs the nw_ref oracle (inside sbatch; NW copy of notes/swg_short3/cosim_swgs.sh).
# Env: TREE (default dphls_short4), TAGX, CLK, COSIM_SETUP=1 (manual xsim with -maxdeltaid), PAIRS=<file>.
# Usage: cosim_short.sh <PE> <NB> <L> <npairs> <seed> <kind> <kbmax> [extra -D]
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
PE=$1; NB=$2; L=$3; N=$4; SEED=$5; KIND=$6; KBM=$7; shift 7; XDEF="$*"
PY=$HOME/programs/miniconda/bin/python3
NAME=cosim_s4_pe${PE}_nb${NB}_L${L}_${KIND}_n${N}_s${SEED}_kb${KBM}${TAGX:+_$TAGX}
W=/scratch/$USER/tpack/${NAME}_${SLURM_JOB_ID:-x}; rm -rf $W; mkdir -p $W; cd $W
cp -r $REPO/${TREE:-dphls_short4_clk} src; echo "TREE=${TREE:-dphls_short4_clk}"; D=$W/src
if [ -n "${PAIRS:-}" ]; then cp $PAIRS $W/pairs.txt; else $PY $REPO/tools/nw_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o $W/pairs.txt; fi  # PAIRS=<file>: custom dataset
SM=2; SX=-3; SG=-1
$PY $REPO/tools/nw_ref.py oracle $W/pairs.txt -o $W/oracle.txt
CF="-DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI -DFAST_IO -DFAST_KB -DFAST_KB_MAX=$KBM -DFAST_TBOUT=3 -DFAST_DIFF $XDEF -I$D/kernels/global_linear -I$D/include"
cat > run.tcl <<TCL
open_project -reset prj
set_top seq_align_multiple_static
add_files $D/src/short_top.cpp -cflags "$CF"
add_files -tb $D/tb/tb_global_linear.cpp -cflags "$CF"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period ${CLK:-3.333} -name default
csim_design -argv "$W/pairs.txt $W/csim_out.txt $SM $SX $SG"
csynth_design
cosim_design -argv "$W/pairs.txt $W/cosim_out.txt $SM $SX $SG" -rtl verilog ${COSIM_SETUP:+-setup}
exit
TCL
rm -f $W/cosim_out.txt
vitis-run --mode hls --tcl run.tcl > hls.log 2>&1 || true
if [ -n "${COSIM_SETUP:-}" ]; then  # manual cosim: vectors -> xsim with a raised delta limit -> RTL post-check
  SD=$W/prj/sol/sim; ARGS="$W/pairs.txt $W/cosim_out.txt $SM $SX $SG"
  { cat $SD/verilog/run_sim.tcl; ls $SD; ls $SD/wrapc_pc 2>/dev/null; } > $W/simdir.txt
  sed -i -E "s#(bin/xsim )#\1-maxdeltaid ${MAXDELTA:-1000000} #" $SD/verilog/run_xsim.sh
  rm -f $W/cosim_out.txt
  { echo "== vectors"; ( cd $SD/wrapc && ./cosim.tv.exe $ARGS ) 2>&1 | tail -5
    echo "== xsim"; ( cd $SD/verilog && bash run_xsim.sh ) 2>&1 | grep -E "RTL Simulation|FATAL|ERROR|Error|finish" | tail -20
    rm -f $W/cosim_out.txt
    if [ -n "${CORRUPT_TV:-}" ]; then  # negative control: flip the RTL output vectors before the post-check
      echo "== corrupt"; find $SD/tv -type f | grep -i rtldatafile | head -20
      for f in $(find $SD/tv -type f | grep -i rtldatafile | grep -i autotvout); do
        $PY - $f <<'PYC'
import sys
p=sys.argv[1]; d=bytearray(open(p,'rb').read()); n=0
for i in range(len(d)//4, len(d), 7): d[i]^=0x5A; n+=1
open(p,'wb').write(bytes(d)); print('corrupted',n,'of',len(d),'bytes in',p)
PYC
      done
    fi
    echo "== post-check"; ( cd $SD/wrapc_pc && ./cosim.pc.exe $ARGS ) 2>&1 | tail -5; } >> hls.log 2>&1 || true
  cp $W/simdir.txt $REPO/notes/short4/cosim/${NAME}.simdir.txt
fi
OUT=$REPO/notes/nws_clk/cosim; mkdir -p $OUT
{ echo "TREE=${TREE:-dphls_short4_clk} CLK=${CLK:-3.333} XDEF=$XDEF"; grep -E "ERROR|Cosim|TB done|deadlock|DEADLOCK" hls.log | tail -12
  echo "csim:";  $PY $REPO/tools/nw_ref.py compare $W/oracle.txt $W/csim_out.txt | head -3 || true
  echo "cosim:"; $PY $REPO/tools/nw_ref.py compare $W/oracle.txt $W/cosim_out.txt | head -3 || true
  find $W/prj -name "*cosim.rpt" -exec cat {} \; ; } > $OUT/$NAME.txt 2>&1
cp hls.log $OUT/$NAME.hls.log
find $W/prj -name "*Fill*verbose.sched.rpt" -exec cp {} $OUT/ \; 2>/dev/null || true
cat $OUT/$NAME.txt
rm -rf $W
