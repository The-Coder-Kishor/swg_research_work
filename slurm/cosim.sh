#!/bin/bash
# Vitis HLS C/RTL co-simulation of the selected design on a small case, output compared with tools/swg_ref.py.
# Checks the RTL (free-running hls::task fill / walkers, FIFOs persisting across calls) for deadlock and mismatches.
# Small case: NB=1, ~50 pairs, several kernel calls (FAST_KB_MAX=4). PE must be a multiple of 64 and SL one of
# 128/256/512 (static_asserts in short_top.cpp), so the smallest legal case is PE = MAX_QUERY_LENGTH = 64,
# MAX_REFERENCE_LENGTH = 128 (pairs generated with maxlen 64).
# Usage: PRESET=<p> sbatch slurm/cosim.sh     knobs: CPE (64) CL_R (128) CN (50) CKIND (mix) CSEED (3) CSC (d) CKBM (4)
#SBATCH -J swg_cosim
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --time=12:00:00
#SBATCH --output=logs/%x-%j.out
set -o pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
CPE=${CPE:-64}; CL_R=${CL_R:-128}; CN=${CN:-50}; CKIND=${CKIND:-mix}; CSEED=${CSEED:-3}; CSC=${CSC:-d}; CKBM=${CKBM:-4}
case $CSC in d) S="2 -3 -2 -1";; e) S="2 -3 -2 -2";; p) S="3 -1 -1 -1";; q) S="1 -4 -2 -2";; u) S="1 -1 -1 -1";; esac
[ -n "${FIXED_SC:-}" ] && S="$FIXED_SC"   # fixed-scoring builds: cosim at the compiled scoring
read SM SX SO SE <<< "$S"
TG=${DESIGN}_pe${CPE}_${CKIND}_n${CN}_s${CSEED}_${CSC}
OUT=$REPO/out/cosim/$TG; rm -rf $OUT; mkdir -p $OUT
W=$SCRATCH/cosim_${TG}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W || exit 1
D=$REPO/designs/$DESIGN
$PY $REPO/tools/swg_ref.py gen --kind $CKIND --n $CN --maxlen $CPE --seed $CSEED -o $OUT/pairs.txt
$PY $REPO/tools/swg_ref.py oracle $OUT/pairs.txt -o $OUT/oracle.txt --pe $CPE --maxlen $CPE --int-bits 12 \
    --match $SM --mismatch $SX --open $SO --extend $SE > $OUT/stats.txt
CF="-DMAX_QUERY_LENGTH=$CPE -DMAX_REFERENCE_LENGTH=$CL_R -DPE_NUM=$CPE -DN_BLOCKS=1 -DVPP_CLI -DFAST_IO -DFAST_KB \
-DFAST_KB_MAX=$CKBM -DFAST_TBOUT=3 ${EXTRA_DEFS:-} -I$D/kernels/local_affine -I$D/include"
cat > run.tcl <<T
open_project -reset prj
set_top $KERNEL_NAME
add_files $D/src/short_top.cpp -cflags "$CF"
add_files -tb $D/tb/tb_local_affine.cpp -cflags "$CF"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period 3.333
config_compile -pipeline_loops 0
csynth_design
cosim_design -argv "$OUT/pairs.txt $OUT/kernel.txt $SM $SX $SO $SE" -trace_level none
exit
T
vitis-run --mode hls --tcl run.tcl > $OUT/hls.log 2>&1; rc=$?
cp -r prj/sol/sim/report/. $OUT/ 2>/dev/null || true
{ echo "tag=$TG rc=$rc"
  grep -E "C/RTL co-simulation finished: (PASS|FAIL)|DEADLOCK|deadlock (is )?detected|^ERROR" $OUT/hls.log | head -20
  $PY $REPO/tools/swg_ref.py compare $OUT/oracle.txt $OUT/kernel.txt --ignore-score; } > $OUT/compare.txt 2>&1
cat $OUT/compare.txt
m=$(grep -oE "mismatches=[0-9]+" $OUT/compare.txt | cut -d= -f2)
if [ $rc = 0 ] && grep -q "co-simulation finished: PASS" $OUT/hls.log && [ "${m:-x}" = 0 ] && ! grep -qE "DEADLOCK|deadlock (is )?detected" $OUT/hls.log; then
  echo "COSIM_PASS $TG"; r=0; else echo "COSIM_FAIL $TG"; r=1; fi
cd /; rm -rf $W; exit $r
