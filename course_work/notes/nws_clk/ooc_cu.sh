#!/bin/bash
# notes/nws_clk copy of notes/short4/ooc_cu.sh (same HLS / export_design -flow impl flow) with:
#  - TREE selectable (dphls_short4 = base, dphls_short4_clk = fixes), outputs in notes/nws_clk/ooc/<tag>/
#  - extra population reports from the routed DCP: per-process endpoint counts below slack thresholds, logic-level
#    distribution of the worst 2000 paths into FillTask / WalkTask, high-fanout nets with timing and load types.
# Usage (inside sbatch): TREE=<dir under repo> VCLK=<ns> KEEP_DCP=1 ooc_cu.sh <tag> <PE> <NB> <L> [extra -D]
set -o pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
TG=$1; PE=$2; NB=$3; L=$4; shift 4; X="$*"
W=/scratch/$USER/tpack/nwsclk_ooc_${TG}_${SLURM_JOB_ID:-x}; rm -rf $W; mkdir -p $W && cd $W || exit 1
D=$REPO/${TREE:-dphls_short4}
OUT=$REPO/notes/nws_clk/ooc/$TG; rm -rf $OUT; mkdir -p $OUT
cp -r $D src_snapshot; D=$W/src_snapshot
CF="-DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI -DFAST_IO -DFAST_KB -DFAST_KB_MAX=64 -DFAST_TBOUT=3 -DFAST_DIFF -I$D/kernels/global_linear -I$D/include $X"
cat > run.tcl <<T
open_project -reset prj
set_top seq_align_multiple_static
add_files $D/src/short_top.cpp -cflags "$CF"
open_solution -reset sol -flow_target vitis
set_part xcu50-fsvh2104-2-e
create_clock -period ${CLK:-3.333}
config_compile -pipeline_loops 0
csynth_design
${VCLK:+config_export -vivado_clock $VCLK}
export_design -flow impl -format xo
exit
T
echo "CLK=${CLK:-3.333} VCLK=${VCLK:-} TREE=${TREE:-dphls_short4} CF=$CF host=$(hostname)" > $OUT/params.txt
vitis-run --mode hls --tcl run.tcl > $OUT/hls.log 2>&1
cp prj/sol/syn/report/csynth.rpt $OUT/ 2>/dev/null
cp prj/sol/impl/report/verilog/*.rpt $OUT/ 2>/dev/null
DCP=$(find prj/sol/impl -name "*_routed.dcp" | head -1); echo "DCP=$DCP" >> $OUT/params.txt
if [ -n "$DCP" ]; then
cat > rep.tcl <<T
open_checkpoint $DCP
report_timing_summary -max_paths 20 -file $OUT/timing_summary.rpt
report_timing -max_paths 200 -nworst 1 -sort_by group -file $OUT/worst200.rpt
report_high_fanout_nets -timing -load_types -max_nets 40 -file $OUT/high_fanout.rpt
report_design_analysis -congestion -complexity -file $OUT/congestion.rpt
report_utilization -hierarchical -hierarchical_depth 4 -file $OUT/util_hier.rpt
report_route_status -file $OUT/route_status.rpt
set fo [open $OUT/pop.txt w]
puts \$fo "process thr_slack endpoints_below (one path per endpoint, setup)"
foreach p {FillTask WalkTask Gather AxiW LoaderQ LoaderR} {
  set cells [get_cells -hier -filter "NAME =~ *\${p}* && IS_SEQUENTIAL"]
  catch { report_timing -delay_type max -max_paths 5 -nworst 1 -sort_by slack -to \$cells -file $OUT/proc_worst_\${p}.rpt }
  foreach thr {0.0 0.1 0.2 0.3} {
    set n 0
    catch { set n [llength [get_timing_paths -delay_type max -max_paths 100000 -nworst 1 -slack_lesser_than \$thr -to \$cells]] }
    puts \$fo "\$p \$thr \$n"
  }
  catch { report_design_analysis -logic_level_distribution -of_timing_paths [get_timing_paths -delay_type max -max_paths 2000 -nworst 1 -to \$cells] -file $OUT/lld_\${p}.rpt }
}
close \$fo
catch { report_timing -delay_type max -max_paths 5 -nworst 1 -sort_by slack -to [get_cells -hier -filter {IS_SEQUENTIAL && NAME !~ *grp_ShortCore* && NAME !~ *ShortCore*}] -file $OUT/proc_worst_cu_io.rpt }
catch { report_timing -delay_type max -max_paths 40 -nworst 1 -unique_pins -sort_by slack -to [get_cells -hier -filter {IS_SEQUENTIAL && NAME =~ *FillTask*}] -file $OUT/fill_worst40.rpt }
catch { report_timing -delay_type max -max_paths 40 -nworst 1 -unique_pins -sort_by slack -to [get_cells -hier -filter {IS_SEQUENTIAL && NAME =~ *WalkTask*}] -file $OUT/walk_worst40.rpt }
T
[ -n "${KEEP_DCP:-}" ] && cp $DCP $OUT/routed.dcp
vivado -mode batch -source rep.tcl -nojournal -log $OUT/rep_vivado.log > /dev/null 2>&1
fi
grep -E "WNS|Fmax|ERROR|200-885|200-880" $OUT/hls.log | tail -20 > $OUT/summary.txt
cd /; rm -rf $W
echo NWSCLK_OOC_DONE $TG
