# Vivado power estimate of a routed chip checkpoint: vivado -mode batch -source power_report.tcl -tclargs <dcp> <outdir>
# Vectorless (default 12.5 % toggle on undriven inputs, propagated); the kernel clock as constrained in the DCP.
lassign $argv dcp out
file mkdir $out
open_checkpoint $dcp
report_power -file $out/power.rpt -hierarchical_depth 4
report_clocks -file $out/clocks.rpt
puts "POWER_DONE $out"
