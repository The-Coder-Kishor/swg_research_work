set P [lindex $argv 0]
set MAXN [lindex $argv 1]
set MAXS [lindex $argv 2]
set PERIOD 3.0
set WB 128
if {[llength $argv] > 3} { set PERIOD [lindex $argv 3] }
if {[llength $argv] > 4} { set WB [lindex $argv 4] }
set part xcu50-fsvh2104-2-e

read_verilog nw_pe.v
read_verilog nw_chain.v
read_verilog nw_array.v
synth_design -top nw_array -part $part -mode out_of_context -generic P=$P -generic MAXN=$MAXN -generic MAXS=$MAXS -generic WB=$WB -flatten_hierarchy rebuilt
create_clock -period $PERIOD -name clk [get_ports clk]
report_utilization -file util_synth.rpt
report_timing_summary -max_paths 5 -file timing_synth.rpt

opt_design
place_design
phys_opt_design
route_design
phys_opt_design
report_utilization -file util_route.rpt
report_timing_summary -max_paths 10 -file timing_route.rpt
report_timing -max_paths 1 -file worst_path.rpt
report_timing -max_paths 20 -nworst 1 -unique_pins -file worst20.rpt
exit
