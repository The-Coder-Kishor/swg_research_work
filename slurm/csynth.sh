#!/bin/bash
# HLS C synthesis only (latency / II / resource estimate per engine). Usage: PRESET=<p> sbatch slurm/csynth.sh
#SBATCH -J swg_csynth
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
OUT=$REPO/out/csynth/$BUILD_NAME; rm -rf $OUT; mkdir -p $OUT
W=$SCRATCH/csynth_${BUILD_NAME}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
cat > run.tcl <<T
open_project -reset prj
set_top $KERNEL_NAME
add_files $REPO/designs/$DESIGN/src/short_top.cpp -cflags "$DEFS $INCS"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period $(awk "BEGIN{printf \"%.3f\", 1000/$FREQ}")
config_compile -pipeline_loops 0
csynth_design
exit
T
vitis-run --mode hls --tcl run.tcl > $OUT/hls.log 2>&1
cp -r prj/sol/syn/report/. $OUT/
grep -E "ERROR|Estimated Fmax|II Violation" $OUT/hls.log | tail -20 | tee $OUT/summary.txt
cd /; rm -rf $W; echo CSYNTH_DONE $OUT
