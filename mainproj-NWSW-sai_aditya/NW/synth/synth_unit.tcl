# args: P MAXN MAXS PERIOD WB
set P [lindex $argv 0]
set MAXN [lindex $argv 1]
set MAXS [lindex $argv 2]
set PERIOD [lindex $argv 3]
set WB [lindex $argv 4]
set MEMU 1
if {[llength $argv] > 5} { set MEMU [lindex $argv 5] }
set part xcu50-fsvh2104-2-e
read_verilog nw_pe.v
read_verilog nw_chain.v
read_verilog nw_array.v
read_verilog sw_unit.v
synth_design -top sw_unit -part $part -mode out_of_context -generic P=$P -generic MAXN=$MAXN -generic MAXS=$MAXS -generic WB=$WB -generic MEM_URAM=$MEMU -flatten_hierarchy rebuilt
create_clock -period $PERIOD -name clk [get_ports clk]
report_utilization -file util_synth.rpt
opt_design
place_design
phys_opt_design
route_design
phys_opt_design
report_utilization -file util_route.rpt
report_timing_summary -max_paths 10 -file timing_route.rpt
report_timing -max_paths 20 -nworst 1 -unique_pins -file worst20.rpt
exit
