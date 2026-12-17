# Out-of-context synthesis of sw_top to check that relay registers survive and to count resources.
# usage: vivado -mode batch -source synth_top.tcl -tclargs <NA> <period>
set NA [lindex $argv 0]
set PERIOD 3.0
if {[llength $argv] > 1} { set PERIOD [lindex $argv 1] }
set part xcu50-fsvh2104-2-e
read_verilog sw_pe.v
read_verilog sw_chain.v
read_verilog sw_array.v
read_verilog sw_unit.v
read_verilog nw_wcap.v
read_verilog sw_top.v
synth_design -top sw_top -part $part -mode out_of_context -generic NA=$NA -flatten_hierarchy rebuilt
create_clock -period $PERIOD -name clk [get_ports clk]
report_utilization -file util_synth.rpt
puts "SYN_DONE"
set srl [get_cells -quiet -hier -filter {REF_NAME =~ SRL* || REF_NAME =~ RAM32* }]
puts "SYN srl_or_lutram_cells [llength $srl]"
foreach pat {*rly* *arl* *orl* *mclr_p* *mclr_a* *en_mid* *en_cnt* *go_a* *sel_a* *cap_b* *sel_b* *used.cap* *used.selr* *used.en*} {
    set c [get_cells -quiet -hier -filter "NAME =~ $pat && PRIMITIVE_LEVEL == LEAF"]
    set ff 0; set sr 0
    foreach x $c { set rf [get_property REF_NAME $x]; if {[string match FD* $rf]} { incr ff } else { incr sr } }
    puts "SYN pattern $pat leaf_cells [llength $c] flipflops $ff other $sr"
}
foreach x [lsort -unique [get_property REF_NAME [get_cells -quiet -hier -filter {NAME =~ *rly* && PRIMITIVE_LEVEL == LEAF}]]] { puts "SYN rly_types $x" }
report_utilization -hierarchical -hierarchical_depth 3 -file util_hier.rpt
set u [report_utilization -return_string]
foreach l [split $u "\n"] { if {[regexp {CLB LUTs|CLB Registers|LUT as Memory|LUT as Logic|URAM|Block RAM Tile} $l]} { puts "SYN util $l" } }
exit
