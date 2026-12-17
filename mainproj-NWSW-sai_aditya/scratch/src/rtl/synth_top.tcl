set P [lindex $argv 0]
set NA [lindex $argv 1]
set MAXN [lindex $argv 2]
set MAXS [lindex $argv 3]
set PERIOD 3.5
if {[llength $argv] > 4} { set PERIOD [lindex $argv 4] }
set STRAT ""
if {[llength $argv] > 5} { set STRAT [lindex $argv 5] }
set part xcu50-fsvh2104-2-e

read_verilog nw_pe.v
read_verilog nw_chain.v
read_verilog nw_array3.v
read_verilog nw_unit.v
read_verilog nw_wcap.v
read_verilog nw_top.v
synth_design -top nw_top -part $part -mode out_of_context -generic P=$P -generic NA=$NA -generic MAXN=$MAXN -generic MAXS=$MAXS -flatten_hierarchy rebuilt
create_clock -period $PERIOD -name clk [get_ports clk]
report_utilization -file util_synth.rpt
report_timing_summary -max_paths 5 -file timing_synth.rpt

if {$STRAT eq "explore"} {
    opt_design -directive Explore
    place_design -directive Explore
    phys_opt_design -directive AggressiveExplore
    route_design -directive Explore
    phys_opt_design -directive AggressiveExplore
} else {
    opt_design
    place_design
    phys_opt_design
    route_design
    phys_opt_design
}
report_utilization -file util_route.rpt
report_timing_summary -max_paths 10 -file timing_route.rpt
report_timing -max_paths 1 -file worst_path.rpt
report_timing -max_paths 20 -nworst 1 -unique_pins -file worst20.rpt
exit
