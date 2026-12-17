set P [lindex $argv 0]
set PERIOD 3.5
if {[llength $argv] > 1} { set PERIOD [lindex $argv 1] }
set part xcu50-fsvh2104-2-e

read_verilog sw_pe.v
read_verilog sw_chain.v
synth_design -top sw_chain -part $part -mode out_of_context -generic P=$P -flatten_hierarchy rebuilt
create_clock -period $PERIOD -name clk [get_ports clk]
report_utilization -file util_synth.rpt
report_timing_summary -max_paths 5 -file timing_synth.rpt

opt_design
place_design
route_design
report_utilization -file util_route.rpt
report_timing_summary -max_paths 5 -file timing_route.rpt
report_timing -max_paths 20 -nworst 1 -file worst20.rpt
exit
