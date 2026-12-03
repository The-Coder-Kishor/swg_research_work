# Hard-block placement (hbp) pblock check: apply a locs file from tools/hbp_place.py --pblock to an unplaced checkpoint
# and report the engine pblocks (no placement). Quick sanity run before a full tcl/hbp_run.tcl.
# Usage: TCL=tcl/hbp_pbcheck.tcl TCL_ARGS="<dcp> <outdir> <locs_pb.tcl>" sbatch -c 4 --mem=64G slurm/vivado_tcl.sh
# Writes <outdir>/pblocks.txt (HBP_PB lines), pblock_util_preplace.rpt, baseline.txt (slices the engines use in the
# source placement, for comparison with the pblock sizes), drc.rpt.
lassign $argv dcp out locs
file mkdir $out
set t0 [clock seconds]
open_checkpoint $dcp
# baseline: SLICEs used per engine (FillTask + its 2 walkers + words FIFOs) in the source checkpoint
if {![file exists $out/baseline.txt]} {
set f [open $out/baseline.txt w]
foreach k [lsort -unique [lmap c [get_cells -hier -quiet -filter {NAME =~ */KPN_U0 && !IS_PRIMITIVE}] {set c}]] {
  set all [get_cells -quiet -hier -filter "IS_PRIMITIVE && NAME =~ $k/* && REF_NAME !~ RAMB* && REF_NAME != DSP48E2"]
  foreach e {0 1 2 3} {
    set c [filter -quiet $all "NAME =~ $k/FillTask_${e}_U0/* || NAME =~ $k/WalkTask_${e}_*_U0/* || NAME =~ $k/words_${e}_*_U/*"]
    if {[llength $c] == 0} continue
    set s [get_sites -quiet -of_objects $c]
    set m "BASE $k e$e cells [llength $c] slices [llength $s] clock_regions [llength [get_clock_regions -quiet -of_objects $s]]"
    puts $m; puts $f $m
  }
}
close $f
}
route_design -unroute
place_design -unplace
source $locs
set pbs [get_pblocks -quiet hbp_cu*]
foreach p $pbs { report_utilization -pblocks $p -append -file $out/pblock_util.rpt }
catch { report_drc -file $out/drc.rpt } e
puts "HBP_PBCHECK pblocks [llength $pbs] minutes [expr {([clock seconds] - $t0) / 60}]"
puts HBP_PBCHECK_DONE
