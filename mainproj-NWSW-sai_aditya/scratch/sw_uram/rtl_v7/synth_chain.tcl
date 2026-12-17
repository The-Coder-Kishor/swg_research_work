set PERIOD [lindex $argv 0]
set part xcu50-fsvh2104-2-e
read_verilog sw_pe.v
read_verilog sw_chain.v
synth_design -top sw_chain -part $part -mode out_of_context -generic P=25 -generic AW=9 -generic HW=9 -flatten_hierarchy rebuilt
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
