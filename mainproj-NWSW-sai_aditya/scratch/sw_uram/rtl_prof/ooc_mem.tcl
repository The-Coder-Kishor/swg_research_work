# OOC place-and-route of one sw_array at the real kernel period, placed in a region like the real one.
# env: MEMU (1 = URAM, 0 = BRAM), REGION (e.g. CLOCKREGION_X0Y4:CLOCKREGION_X0Y5), PERIOD (default 3.0)
set part xcu50-fsvh2104-2-e
set memu $::env(MEMU)
set per 3.0
if {[info exists ::env(PERIOD)]} { set per $::env(PERIOD) }
read_verilog sw_pe.v
read_verilog sw_chain.v
read_verilog sw_array.v
synth_design -top sw_array -part $part -mode out_of_context -generic P=25 -generic MAXN=256 -generic MAXS=8 -generic MEM_URAM=$memu -flatten_hierarchy rebuilt
create_clock -period $per -name clk [get_ports clk]
set pb [create_pblock pb_arr]
resize_pblock $pb -add $::env(REGION)
add_cells_to_pblock $pb [get_cells -hier -filter {PRIMITIVE_LEVEL == LEAF}]
set_property CONTAIN_ROUTING 1 $pb
report_utilization -file util_synth.rpt
opt_design
place_design
phys_opt_design
route_design
phys_opt_design
report_utilization -file util_route.rpt
report_timing_summary -max_paths 10 -file timing_route.rpt
report_timing -max_paths 20 -nworst 1 -unique_pins -file worst20.rpt
proc wpath {tag from to} {
    set p [get_timing_paths -quiet -setup -max_paths 1 {*}$from {*}$to]
    if {[llength $p] == 0} { puts "OOCMEM $tag none"; return }
    puts "OOCMEM $tag slack [get_property SLACK $p] levels [get_property LOGIC_LEVELS $p] net [get_property DATAPATH_NET_DELAY $p] from [get_property STARTPOINT_PIN $p] to [get_property ENDPOINT_PIN $p]"
}
set mems [get_cells -hier -filter {PRIMITIVE_LEVEL == LEAF && (REF_NAME =~ RAMB* || REF_NAME =~ URAM*)}]
puts "OOCMEM memories [llength $mems] [lsort -unique [get_property REF_NAME $mems]]"
wpath into_mem {} [list -to $mems]
wpath out_of_mem [list -from $mems] {}
set rdr [get_cells -quiet -hier -filter {PRIMITIVE_LEVEL == LEAF && (NAME =~ *rd2_reg* || NAME =~ *bits_r_reg* || NAME =~ *rd_reg*)}]
if {[llength $rdr] > 0} { wpath from_readregs [list -from $rdr] {} }
set ws [get_timing_paths -setup -max_paths 1]
puts "OOCMEM worst slack [get_property SLACK $ws] from [get_property STARTPOINT_PIN $ws] to [get_property ENDPOINT_PIN $ws]"
puts "OOCMEM_DONE"
exit
