set d $::env(NWDIAG)
file mkdir $d
report_timing_summary -max_paths 5 -file $d/timing_summary.rpt
report_timing -max_paths 40 -nworst 1 -unique_pins -setup -file $d/worst40.rpt
report_route_status -file $d/route_status.rpt
report_design_analysis -congestion -file $d/congestion.rpt
report_utilization -slr -file $d/slr.rpt
write_checkpoint -force $d/routed.dcp
report_clocks -file $d/clocks.rpt
