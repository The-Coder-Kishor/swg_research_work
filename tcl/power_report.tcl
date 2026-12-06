# Vivado power estimate of a routed chip checkpoint: vivado -mode batch -source power_report.tcl -tclargs <dcp> <outdir>
# Vectorless (default 12.5 % toggle on undriven inputs, propagated); the kernel clock as constrained in the DCP.
lassign $argv dcp out tr depth
if {$depth eq ""} { set depth 4 }
# tr (optional): default toggle rate in % for all undriven nets (vectorless default 12.5); the systolic array toggles more
file mkdir $out
open_checkpoint $dcp
if {$tr ne ""} { set_switching_activity -default_toggle_rate $tr; set_switching_activity -deassert_resets }
report_power -file $out/power.rpt -hierarchical_depth $depth
report_clocks -file $out/clocks.rpt
puts "POWER_DONE $out"
