set P [lindex $argv 0]
set PERIOD [lindex $argv 1]
set part xcu50-fsvh2104-2-e
read_verilog nw_pe.v
read_verilog nw_chain.v
synth_design -top nw_chain -part $part -mode out_of_context -generic P=$P -flatten_hierarchy rebuilt
create_clock -period $PERIOD -name clk [get_ports clk]
opt_design
place_design
phys_opt_design
route_design
phys_opt_design
report_utilization -file util_route.rpt
report_timing_summary -max_paths 5 -file timing_route.rpt
report_timing -max_paths 30 -nworst 1 -unique_pins -setup -file worst30.rpt
exit
