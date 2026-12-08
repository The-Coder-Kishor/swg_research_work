# fanout_rl.tcl (2026-12-09, placement fix F2 from the R1g layout analysis): v++ hook
# run.impl_1.STEPS.PLACE_DESIGN.TCL.POST. Placement-aware replication of the two high-fanout drivers behind most of
# rl's worst setup paths: the words-FIFO address registers (words_*_U/addr_reg, fanout ~100 SRL16E address pins, 79 of
# the worst 200 paths) and the fill token register in_tok_reg (fanout 353 to every PE's q_next latch, 42 paths).
set o [expr {[info exists ::env(PRESCALE_OUT)] ? $::env(PRESCALE_OUT) : "."}]
file mkdir $o
set log [open $o/fanout_rl.log w]
set c1 [get_cells -quiet -hier -filter {IS_SEQUENTIAL && NAME =~ "*/KPN_U0/words_*_U/addr_reg*"}]
set c2 [get_cells -quiet -hier -filter {IS_SEQUENTIAL && NAME =~ "*/FillTask_*_U0/in_tok_reg_*"}]
puts $log "words addr regs: [llength $c1]  in_tok regs: [llength $c2]"
set nets [get_nets -quiet -of_objects [get_pins -quiet -of_objects [concat $c1 $c2] -filter {DIRECTION == OUT}]]
set nets [filter -quiet $nets {FLAT_PIN_COUNT > 17}]
puts $log "nets to replicate: [llength $nets]"
foreach n [lrange $nets 0 9] { puts $log "  $n fanout [expr {[get_property FLAT_PIN_COUNT $n] - 1}]" }
flush $log
if {[llength $nets]} { catch { phys_opt_design -force_replication_on_nets $nets } r; puts $log "phys_opt: $r" }
report_timing_summary -max_paths 5 -file $o/fanout_rl_post_timing.rpt
close $log
