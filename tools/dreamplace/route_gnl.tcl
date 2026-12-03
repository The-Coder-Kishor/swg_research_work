# Benchmark check: open the RapidWright DCP built from DREAMPlaceFPGA's .phys, check placement legality, route it.
lassign $argv dcp out
file mkdir $out
open_checkpoint $dcp
set fh [open $out/summary.txt w]; puts $fh "PLACED_CELLS [llength [get_cells -hier -filter {IS_PRIMITIVE && STATUS == PLACED || IS_PRIMITIVE && STATUS == FIXED}]] UNPLACED [llength [get_cells -hier -filter {IS_PRIMITIVE && STATUS == UNPLACED && REF_NAME != GND && REF_NAME != VCC}]]"; close $fh
report_drc -file $out/drc_placed.rpt
set t [clock seconds]
route_design
puts "ROUTE_S [expr {[clock seconds]-$t}]"
report_route_status -file $out/route_status.rpt
report_timing_summary -file $out/timing.rpt
puts [exec grep -A3 "Design Route Status" $out/route_status.rpt]
set fh [open $out/summary.txt a]; puts $fh "ROUTE_S [expr {[clock seconds]-$t}]"; close $fh
exec sh -c "grep -A12 'Design Route Status' $out/route_status.rpt >> $out/summary.txt"
