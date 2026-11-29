#!/bin/bash
# Diagnostic small csynth (default PE=64, NB=1) that keeps HLS's verbose schedule / binding reports, to trace
# pipeline-depth and critical-path causes quickly. Usage: PRESET=<p> [DPE=64] [DNB=1] sbatch slurm/hlsdiag.sh
#SBATCH -J swg_hlsdiag
#SBATCH --cpus-per-task=4
#SBATCH --mem=32G
#SBATCH --output=logs/%x-%j.out
set -o pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
DPE=${DPE:-64}; DSL=${DSL:-128}; DNB=${DNB:-1}; D=$REPO/designs/$DESIGN
OUT=$REPO/out/hlsdiag/${DESIGN}_pe${DPE}_nb${DNB}; rm -rf $OUT; mkdir -p $OUT
W=$SCRATCH/hlsdiag_${DESIGN}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W || exit 1
CF="-DMAX_QUERY_LENGTH=$DPE -DMAX_REFERENCE_LENGTH=$DSL -DPE_NUM=$DPE -DN_BLOCKS=$DNB -DVPP_CLI -DFAST_IO -DFAST_KB \
-DFAST_KB_MAX=64 -DFAST_TBOUT=3 ${EXTRA_DEFS:-} -I$D/kernels/local_affine -I$D/include"
cat > run.tcl <<T
open_project -reset prj
set_top $KERNEL_NAME
add_files $D/src/short_top.cpp -cflags "$CF"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period 3.333
config_compile -pipeline_loops 0
csynth_design
exit
T
vitis-run --mode hls --tcl run.tcl > $OUT/hls.log 2>&1
cp -r prj/sol/syn/report/. $OUT/ 2>/dev/null
cp prj/sol/.autopilot/db/FillTask*.verbose.sched.rpt prj/sol/.autopilot/db/FillTask*.verbose.bind.rpt $OUT/ 2>/dev/null
grep -E "Estimated Fmax|Pipelining result.*FillLoop" $OUT/hls.log | tee $OUT/summary.txt
cd /; rm -rf $W; echo HLSDIAG_DONE $OUT
