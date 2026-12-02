#!/bin/bash
# One-CU out-of-context place & route: real LUT/FF per engine and Fmax -> how many engines fit and at what clock.
# HLS_PERIOD=<ns> (default 3.333) sets the HLS scheduling clock; tag such runs with OOC_TAG.
# Run this BEFORE committing to a 6-12 h chip build. Usage: PRESET=<p> [VCLK=2.6] sbatch slurm/ooc.sh
#SBATCH -J swg_ooc
#SBATCH --cpus-per-task=8
#SBATCH --mem=96G
#SBATCH --output=logs/%x-%j.out
set -o pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
TG=${DESIGN}_nb${NB}_v${VCLK:-2.6}${OOC_TAG:+_$OOC_TAG}   # OOC_TAG: optional suffix (probes)
OUT=$REPO/out/ooc/$TG; rm -rf $OUT; mkdir -p $OUT
W=$SCRATCH/ooc_${TG}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W || exit 1
cat > run.tcl <<T
open_project -reset prj
set_top $KERNEL_NAME
add_files $REPO/designs/$DESIGN/src/short_top.cpp -cflags "$DEFS $INCS"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period ${HLS_PERIOD:-3.333}
config_compile -pipeline_loops 0
csynth_design
config_export -vivado_clock ${VCLK:-2.6}
export_design -flow impl -format xo
exit
T
vitis-run --mode hls --tcl run.tcl > $OUT/hls.log 2>&1
cp prj/sol/impl/report/verilog/*.rpt $OUT/ 2>/dev/null
DCP=$(find prj/sol/impl -name "*_routed.dcp" | head -1)
if [ -n "$DCP" ]; then
cat > rep.tcl <<T
open_checkpoint $DCP
report_timing_summary -max_paths 20 -file $OUT/timing_summary.rpt
report_utilization -hierarchical -hierarchical_depth 7 -file $OUT/util_hier.rpt
foreach p {FillTask WalkTask Gather AxiW LoaderQ LoaderR} {
  catch { report_timing -max_paths 5 -nworst 1 -to [get_cells -hier -filter "NAME =~ *\${p}* && IS_SEQUENTIAL"] -file $OUT/proc_worst_\${p}.rpt }
}
T
vivado -mode batch -source rep.tcl -nojournal -log $OUT/vivado.log > /dev/null 2>&1
cp $DCP $OUT/routed.dcp   # kept for later re-reports (slurm/oocrep.sh)
fi
# summary: LUT per engine, OOC Fmax, engines that fit, projected chip GCUPS (chip clk ~0.65 x OOC Fmax, capped 300)
# routed CU total LUTs = top row of the hierarchical report (the HLS impl flow writes no flat *utilization*.rpt)
LUT=$(awk -F'|' '/^\| bd_0_wrapper /{gsub(/ /,"",$4); print $4; exit}' $OUT/util_hier.rpt 2>/dev/null)
WNS=$(awk '/WNS\(ns\)/{getline; getline; print $1; exit}' $OUT/timing_summary.rpt 2>/dev/null)
python3 - "$LUT" "$WNS" "${VCLK:-2.6}" "$NB" <<'P' | tee $OUT/summary.txt
import sys
lut, wns, vclk, nb = sys.argv[1:]
try:
    lut = int(lut); wns = float(wns); vclk = float(vclk); nb = int(nb)
except ValueError:
    print("OOC summary unavailable (see hls.log)"); sys.exit()
fmax = 1000 / (vclk - wns); per = lut / nb; fit = int(440_000 // per)   # ~440k LUT usable for kernels on U50
chip = min(300, 0.65 * fmax)
print(f"CU LUT {lut}  LUT/engine {per:.0f}  OOC Fmax {fmax:.0f} MHz  -> ~{fit} engines fit, chip ~{chip:.0f} MHz")
print(f"projected {fit*256*chip*0.963/1000:.0f} GCUPS  (2 TCUPS needs {2000/(256*chip*0.963/1000):.1f} engines at that clock)")
P
cd /; rm -rf $W; echo OOC_DONE $OUT
