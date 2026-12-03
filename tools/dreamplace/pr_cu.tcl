# Re-place and re-route the CU OOC checkpoint. Usage (via slurm/vivado_tcl.sh):
#   TCL=tools/dreamplace/pr_cu.tcl TCL_ARGS="<in.dcp> <out_dir> <mode> [loc.tcl]" sbatch slurm/vivado_tcl.sh
# mode = vivado : unplace everything, place_design, route_design                    (control)
#        dpf    : unplace everything, fix RAMB/DSP at DREAMPlaceFPGA's sites (loc.tcl), place_design, route_design
#        dpfall : as dpf, plus every LUT/FDRE DREAMPlaceFPGA placed goes to its site/BEL (<dir of loc.tcl>/dpf_sites.txt,
#                 not fixed); place_design then places the cells DREAMPlaceFPGA cannot (SRL, LUTRAM, CARRY8, MUXF, FDSE)
# Both use default place_design / route_design directives and no phys_opt, so only the placement differs.
lassign $argv dcp out mode loc
file mkdir $out
set t0 [clock seconds]
open_checkpoint $dcp
set_param general.maxThreads 4
route_design -unroute
place_design -unplace
set n_fixed 0
if {$mode eq "dpf" || $mode eq "dpfall"} {
  source $loc        ;# defines dict dpf_loc: cell -> site (RAMB36_*/DSP48E2_*)
  foreach {c s} $dpf_loc {
    set cell [get_cells -quiet $c]
    if {$cell eq ""} { puts "DPF missing cell $c"; continue }
    set ref [get_property REF_NAME $cell]
    if {$ref eq "RAMB18E2"} {   ;# DREAMPlaceFPGA places RAMB18 on a RAMB36 site: take its lower half
      regexp {RAMB36_X(\d+)Y(\d+)} $s -> x y; set s RAMB18_X${x}Y[expr {2*$y}]
    }
    if {[catch {place_cell $cell $s} e]} { puts "DPF place_cell $c $s failed: $e"; continue }
    set_property IS_LOC_FIXED 1 $cell
    incr n_fixed
  }
  puts "DPF fixed $n_fixed hard blocks"
}
set n_soft 0; set n_soft_fail 0
if {$mode eq "dpfall"} {
  set fh [open [file join [file dirname $loc] dpf_sites.txt]]
  # place_cell on big batches; a failing batch (one illegal BEL, e.g. an LUT5/LUT6 pair with incompatible pins)
  # is reduced to its still-unplaced cells and split in half recursively, so illegal cells cost O(log n) calls each.
  proc dpf_try {lst} {
    if {![catch {place_cell $lst}]} { return [list [expr {[llength $lst]/2}] 0] }
    set rest {}
    foreach {c sb} $lst { if {[get_property STATUS [get_cells $c]] eq "UNPLACED"} { lappend rest $c $sb } }
    set done [expr {([llength $lst]-[llength $rest])/2}]
    if {[llength $rest] == 0} { return [list $done 0] }
    if {[llength $rest] == 2} { return [list $done 1] }
    set h [expr {([llength $rest]/4)*2}]
    lassign [dpf_try [lrange $rest 0 [expr {$h-1}]]] a1 b1
    lassign [dpf_try [lrange $rest $h end]] a2 b2
    return [list [expr {$done+$a1+$a2}] [expr {$b1+$b2}]]
  }
  set batch {}
  set k 0
  while {[gets $fh line] >= 0} {
    if {[llength $line] != 3} continue
    lassign $line c s b
    if {$b eq "None"} continue
    lappend batch $c $s/$b
    if {[llength $batch] >= 4000} {
      lassign [dpf_try $batch] a f; incr n_soft $a; incr n_soft_fail $f; set batch {}
      if {[incr k] % 10 == 0} { set pf [open $out/progress.txt w]; puts $pf "soft placed $n_soft failed $n_soft_fail [clock format [clock seconds]]"; close $pf }
    }
  }
  if {[llength $batch]} { lassign [dpf_try $batch] a f; incr n_soft $a; incr n_soft_fail $f }
  close $fh
  puts "DPF soft cells placed $n_soft failed $n_soft_fail"
  set pre [dict create]
  foreach c [get_cells -hier -filter {IS_PRIMITIVE && STATUS == PLACED}] { dict set pre $c [get_property LOC $c] }
}
set t1 [clock seconds]
place_design
set t2 [clock seconds]
set n_moved 0
if {$mode eq "dpfall"} {
  dict for {c l} $pre { if {[get_property LOC [get_cells $c]] ne $l} { incr n_moved } }
  puts "DPF soft cells moved by place_design: $n_moved of [dict size $pre]"
}
route_design
set t3 [clock seconds]
report_timing_summary -max_paths 10 -file $out/timing_summary.rpt
report_utilization -file $out/util.rpt
report_design_analysis -congestion -file $out/congestion.rpt
set wns [get_property SLACK [get_timing_paths -max_paths 1 -nworst 1 -setup]]
set fh [open $out/result.txt w]
puts $fh "mode $mode  WNS $wns ns @2.6 ns  fixed_hard_blocks $n_fixed  soft_placed $n_soft soft_failed $n_soft_fail moved_by_vivado $n_moved  place_s [expr {$t2-$t1}]  route_s [expr {$t3-$t2}]  total_s [expr {$t3-$t0}]"
close $fh
puts "RESULT mode $mode WNS $wns place_s [expr {$t2-$t1}] route_s [expr {$t3-$t2}]"
write_checkpoint -force $out/routed.dcp
