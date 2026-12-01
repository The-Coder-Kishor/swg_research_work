# Resource survey for CU pblocks (PLAN_2TCUPS C1): for each SLR's dynamic region and each split (by clock-region
# column X < c, or row), count the sites each side would get. A v4_qr CU needs 256 RAMB36, ~106k LUT, 512 DSP, 18 URAM.
# Usage: TCL=tcl/survey_floorplan.tcl TCL_ARGS="<routed.dcp>" sbatch slurm/vivado_tcl.sh
lassign $argv dcp
open_checkpoint $dcp
proc count {pb} {
  set r {}
  foreach t {SLICEL SLICEM RAMB36 DSP48E2 URAM288 BUFGCE} {
    lappend r $t=[llength [get_sites -quiet -of_objects $pb -filter "SITE_TYPE == $t"]]
  }
  return $r
}
proc trial {s keep} {
  set par [get_pblocks pblock_dynamic_SLR$s]
  set pb [create_pblock pb_trial]
  set_property PARENT $par $pb
  resize_pblock $pb -add [get_property GRID_RANGES $par]
  set rm {}
  foreach cr [get_clock_regions -of_objects [get_slrs SLR$s]] { if {[lsearch $keep $cr] < 0} { lappend rm CLOCKREGION_$cr } }
  if {[llength $rm]} { resize_pblock $pb -remove $rm }
  set c [count $pb]
  delete_pblocks $pb
  return $c
}
foreach s {0 1} {
  set crs [get_clock_regions -of_objects [get_slrs SLR$s]]
  puts "SURVEY SLR$s all: [trial $s $crs]"
  foreach cr $crs { puts "SURVEY SLR$s CR $cr: [trial $s [list $cr]]" }
  for {set c 1} {$c < 8} {incr c} {
    set l {}; set r {}
    foreach cr $crs { regexp {X(\d+)Y} $cr -> x; if {$x < $c} { lappend l $cr } else { lappend r $cr } }
    puts "SURVEY SLR$s split X<$c: left [trial $s $l] | right [trial $s $r]"
  }
  set y0 [expr {4 * $s}]
  for {set c 1} {$c < 4} {incr c} {
    set l {}; set r {}
    foreach cr $crs { regexp {Y(\d+)} $cr -> y; if {$y - $y0 < $c} { lappend l $cr } else { lappend r $cr } }
    puts "SURVEY SLR$s split rows<$c: low [trial $s $l] | high [trial $s $r]"
  }
}
puts SURVEY_DONE
