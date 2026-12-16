# Register count of one FillTask engine grouped by HLS variable stem: where the per-PE flip-flops are.
# Usage: vivado -mode batch -source reg_groups.tcl -tclargs <routed.dcp> <out.txt> [cell pattern]
lassign $argv dcp out pat
if {$pat eq ""} { set pat "*FillTask_0_U0*" }
open_checkpoint $dcp
set regs [get_cells -hier -filter "PRIMITIVE_GROUP == REGISTER && NAME =~ $pat"]
set srl  [get_cells -hier -filter "PRIMITIVE_SUBGROUP == SRL && NAME =~ $pat"]
array set n {}
foreach c $regs {
  set leaf [lindex [split [get_property NAME $c] /] end]
  # stem: strip index / bit suffixes (st_ci1_17_V_reg[3] -> st_ci1_V_reg), digits inside words collapsed
  regsub -all {\[[0-9]+\]} $leaf "" s
  regsub -all {_[0-9]+} $s "_N" s
  regsub -all {[0-9]+$} $s "" s
  if {[info exists n($s)]} { incr n($s) } else { set n($s) 1 }
}
set f [open $out w]
puts $f "total_regs [llength $regs] srl [llength $srl]"
foreach {k v} [lsort -stride 2 -index 1 -integer -decreasing [array get n]] { puts $f "$v $k" }
close $f
puts "REGGROUPS_DONE $out"
