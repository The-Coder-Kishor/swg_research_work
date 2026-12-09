# floorplan_cu.tcl (2026-12-01, PLAN_2TCUPS lever C1): one pblock per CU, used as v++ hook
# run.impl_1.STEPS.PLACE_DESIGN.TCL.PRE (slurm/build.sh FLOORPLAN=cu).
# CU k (level0_i/ulp/seq_align_multiple_static_k) sits in SLR (k-1) % 2 (link.cfg slr=), so each SLR holds 2 CUs.
# Each CU gets one half of its SLR's dynamic region: clock-region columns X0-X3 (CUs 1, 2) or X4-X7 (CUs 3, 4).
# Why: on the v4_qr chip (145360) RapidWright saw single fill engines spread over up to 13 clock regions while the
# OOC clock was 372 MHz and the chip clock 237 (ratio 0.638); a compact CU should shorten the long nets.
# The child pblock = parent GRID_RANGES minus the other half's clock regions, so it never leaves the dynamic region.
set o [expr {[info exists ::env(PRESCALE_OUT)] ? $::env(PRESCALE_OUT) : "."}]
file mkdir $o
set log [open $o/floorplan_cu.log w]
# Split column per SLR (env FP_SPLIT0 / FP_SPLIT1, default 4). F1 (146972) at 4: the right half of SLR0 had 336
# BRAM sites for a CU needing 384 (shell / HBM area), so F1b moves the SLR0 split to X3.
set split(0) [expr {[info exists ::env(FP_SPLIT0)] ? $::env(FP_SPLIT0) : 4}]
set split(1) [expr {[info exists ::env(FP_SPLIT1)] ? $::env(FP_SPLIT1) : 4}]
set cus [lsort -dictionary [get_cells -quiet level0_i/ulp/seq_align_multiple_static_*]]
puts $log "CUs: $cus"
foreach cu $cus {
  if {![regexp {_(\d+)$} $cu -> k]} { continue }
  set i [expr {$k - 1}]; set s [expr {$i % 2}]; set h [expr {($i / 2) % 2}]
  set par [get_pblocks pblock_dynamic_SLR$s]
  set pb [create_pblock pb_cu$k]
  set_property PARENT $par $pb
  resize_pblock $pb -add [get_property GRID_RANGES $par]
  set rm {}
  foreach cr [get_clock_regions -of_objects [get_slrs SLR$s]] {
    regexp {X(\d+)Y} $cr -> x
    if {($h == 0 && $x >= $split($s)) || ($h == 1 && $x < $split($s))} { lappend rm CLOCKREGION_$cr }
  }
  resize_pblock $pb -remove $rm
  # opt_design's BUFGCE cells (high-fanout enables) cannot sit in a CLB / BRAM pblock (F1 146972: HDPR-18), so add the
  # CU's primitives except BUFG* (they stay in the parent dynamic pblock)
  set prim [get_cells -quiet -hier -filter "IS_PRIMITIVE && NAME =~ $cu/* && REF_NAME !~ BUFG*"]
  add_cells_to_pblock $pb $prim
  puts $log "  $pb: [llength $prim] primitives (BUFG* excluded)"
  puts $log "$cu -> $pb (parent $par, half $h): removed [llength $rm] clock regions: $rm"
}
catch { report_utilization -pblocks [get_pblocks pb_cu*] -file $o/floorplan_cu_util.rpt }
close $log
