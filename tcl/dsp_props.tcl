# Histogram of DSP48E2 configuration in a routed checkpoint (power-relevant attributes), plus the power of one engine's
# DSPs vs its other cells. vivado -mode batch -source dsp_props.tcl -tclargs <dcp> <outdir>
lassign $argv dcp out
file mkdir $out
open_checkpoint $dcp
set d [get_cells -hier -filter {REF_NAME == DSP48E2}]
set f [open $out/dsp_props.txt w]
puts $f "DSP48E2 cells: [llength $d]"
foreach p {USE_MULT USE_SIMD USE_PATTERN_DETECT AREG BREG CREG MREG PREG ADREG DREG OPMODEREG ALUMODEREG CARRYINREG INMODEREG ACASCREG BCASCREG AMULTSEL BMULTSEL PREADDINSEL} {
    set h [dict create]
    foreach c $d { dict incr h [get_property $p $c] }
    puts $f "$p: $h"
}
# connected / constant inputs of one sample DSP
set c [lindex $d 0]
puts $f "sample: $c"
foreach pin {A B C D} {
    set n [get_nets -quiet -of [get_pins -quiet $c/${pin}[0]]]
    puts $f "  ${pin}[0] net: $n"
}
close $f
# power of the DSPs of one engine vs the whole engine
set eng [lindex [get_cells -hier -filter {NAME =~ *seq_align_multiple_static_1/* && NAME =~ *FillTask_0_U0}] 0]
report_power -file $out/power_dsp.rpt -hierarchical_depth 0
set ed [get_cells -hier -filter "REF_NAME == DSP48E2 && NAME =~ $eng/*"]
puts "engine $eng: [llength $ed] DSPs"
report_power -cells $ed -file $out/power_engine_dsps.rpt
report_power -cells [get_cells -hier -filter "IS_PRIMITIVE && NAME =~ $eng/*"] -file $out/power_engine_all.rpt
puts "DSP_PROPS_DONE $out"
