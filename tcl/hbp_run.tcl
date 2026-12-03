# Hard-block placement (hbp) test bench: re-implement a checkpoint with or without hard-block LOCs and time it.
# Usage: TCL=tcl/hbp_run.tcl TCL_ARGS="<dcp> <outdir> <locs.tcl|none> [cell_pattern] [place_directive]" \
#        sbatch --time=14:00:00 -c 8 --mem=96G slurm/vivado_tcl.sh
# Un-places every non-fixed cell (in the U50 link checkpoint the static shell is locked, so this is the dynamic
# region, as in the v++ impl run), applies <locs.tcl> (place_cell lines from tools/hbp_place.py; "none" = control),
# then place / phys_opt / route / post-route phys_opt with the same directives as the impx relinks.
# A locs file made with tools/hbp_place.py --pblock also creates one child pblock per engine (logic fence); it writes
# $out/pblocks.txt + pblock_util_preplace.rpt when sourced, and pblock_util.rpt is written after routing.
# Result line: HBP_RESULT kernel_clock period_ns wns_ns fmax_mhz
lassign $argv dcp out locs pat pdir
if {$pat eq ""} { set pat "*seq_align_multiple_static*" }
if {$pdir eq ""} { set pdir SSI_SpreadLogic_high }
file mkdir $out
set t0 [clock seconds]
open_checkpoint $dcp
set kc [get_cells -hier -quiet -filter "IS_PRIMITIVE && NAME =~ $pat"]
set ck [get_clocks -quiet -of_objects [get_pins -quiet -of_objects [lindex [get_cells -quiet -filter {REF_NAME == DSP48E2} $kc] 0] -filter {IS_CLOCK}]]
puts "HBP kernel cells [llength $kc], kernel clock $ck"
route_design -unroute
place_design -unplace
if {$locs ne "none"} {
  source $locs
  puts "HBP applied $locs: [llength [get_cells -quiet -filter {IS_LOC_FIXED} $kc]] fixed kernel cells"
}
place_design -directive $pdir
phys_opt_design -directive AggressiveExplore
route_design -directive AggressiveExplore
phys_opt_design -directive AggressiveExplore
report_timing_summary -max_paths 20 -file $out/timing_summary.rpt
report_timing -max_paths 50 -sort_by slack -group $ck -file $out/kernel_worst.rpt
report_utilization -hierarchical -hierarchical_depth 6 -file $out/util_hier.rpt
report_design_analysis -congestion -file $out/congestion.rpt
if {[llength [get_pblocks -quiet hbp_cu*]]} {   ;# engine logic pblocks from tools/hbp_place.py --pblock
  foreach p [get_pblocks hbp_cu*] { catch { report_utilization -pblocks $p -append -file $out/pblock_util.rpt } e }
}
set p [get_timing_paths -max_paths 1 -setup -group $ck]
set per [get_property PERIOD $ck]; set wns [get_property SLACK $p]
set f [expr {1000.0 / ($per - $wns)}]
set fo [open $out/result.txt w]
puts $fo "HBP_RESULT $ck period $per wns $wns fmax [format %.1f $f] locs $locs place $pdir minutes [expr {([clock seconds] - $t0) / 60}]"
close $fo
puts "HBP_RESULT $ck period $per wns $wns fmax [format %.1f $f]"
