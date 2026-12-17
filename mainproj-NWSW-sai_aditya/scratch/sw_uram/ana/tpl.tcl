# Template build: re-place and re-route one array in context under an over-constrained clock, measure its PE paths at the real constraint.
open_checkpoint $::env(DCP)
set base level0_i/ulp/sw_kernel_1/inst/core/core
set T $::env(TPL); set OC $::env(OC)
set clk [get_clocks clk_kernel_00_unbuffered_net]
proc arrpe {tag} {
    global base T
    set ch [get_cells -hier -filter "NAME =~ $base/units\[$T\].u/arr/chain/* && PRIMITIVE_LEVEL == LEAF"]
    set ps [get_timing_paths -setup -from $ch -to $ch -max_paths 3000 -nworst 1 -unique_pins]
    set sl {}; set dp {}; set nd {}
    foreach p $ps { lappend sl [get_property SLACK $p]; lappend dp [get_property DATAPATH_DELAY $p]; lappend nd [get_property DATAPATH_NET_DELAY $p] }
    set sl [lsort -real $sl]; set dp [lsort -real $dp]; set nd [lsort -real $nd]
    set n [llength $sl]; set m [expr {$n/2}]
    puts "TPL $tag unit $T pe_paths $n worst_slack [lindex $sl 0] p10_slack [lindex $sl [expr {$n/10}]] max_datapath [lindex $dp end] median_datapath [lindex $dp $m] median_net [lindex $nd $m]"
    flush stdout
}
proc pop {tag} {
    set paths [get_timing_paths -setup -slack_lesser_than 0.146 -max_paths 100000 -nworst 1 -unique_pins]
    set n 0; set neg 0; set w 1e9
    foreach p $paths { if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue; incr n; set s [get_property SLACK $p]; if {$s < $w} {set w $s}; if {$s < 0} {incr neg} }
    puts "TPL $tag kernel_worst $w below_0.146 $n negative $neg"; flush stdout
}
arrpe before
pop before
set mv [get_cells -hier -filter "NAME =~ $base/units\[$T\].u/arr/* && PRIMITIVE_LEVEL == LEAF && REF_NAME !~ URAM*"]
set inner {}
foreach n [get_nets -quiet -of_objects $mv] {
    if {[get_property TYPE $n] ne "SIGNAL"} continue
    set ok 1
    foreach c [get_cells -quiet -of_objects [get_pins -quiet -leaf -of_objects $n]] { if {![string match "$base/units\\[$T\\].u/arr/*" $c]} { set ok 0; break } }
    if {$ok} { lappend inner $n }
}
puts "TPL moving [llength $mv] cells, internal nets [llength $inner]"
unplace_cell $mv
set_clock_uncertainty -setup $OC $clk
if {[catch {place_design} m]} { puts "TPL PLACE_ERROR $m" }
if {[catch {route_design -nets $inner} m]} { puts "TPL ROUTE_INNER_ERROR $m" }
arrpe after_inner_route_overconstrained
if {[catch {route_design} m]} { puts "TPL ROUTE_ERROR $m" }
set_clock_uncertainty -setup 0 $clk
arrpe after
pop after
write_checkpoint -force $::env(OUT)
puts "TPL_DONE"
exit
