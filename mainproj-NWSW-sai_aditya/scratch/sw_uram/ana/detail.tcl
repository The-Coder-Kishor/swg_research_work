# Read-only: per-path delay split, skew, start/end coordinates, max fanout, for every kernel path with slack < 0.146 ns.
open_checkpoint $::env(DCP)
set th 0.146
if {[info exists ::env(TH)]} { set th $::env(TH) }
set paths [get_timing_paths -setup -slack_lesser_than $th -max_paths 80000 -nworst 1 -unique_pins]
set out [open $::env(OUT) w]
proc xy {pin} {
    set c [get_cells -quiet -of_objects [get_pins -quiet $pin]]
    set l [get_property -quiet LOC $c]
    if {[regexp {_X(\d+)Y(\d+)} $l -> x y]} { return "$x $y [lindex [split $l _] 0]" }
    return "-1 -1 NA"
}
foreach p $paths {
    if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue
    set s [get_property STARTPOINT_PIN $p]; set e [get_property ENDPOINT_PIN $p]
    set mf 0
    foreach n [get_nets -quiet -of_objects $p] { set f [get_property -quiet FLAT_PIN_COUNT $n]; if {$f ne "" && $f > $mf} { set mf $f } }
    puts $out [join [list [get_property SLACK $p] [get_property LOGIC_LEVELS $p] [get_property DATAPATH_DELAY $p] [get_property DATAPATH_LOGIC_DELAY $p] [get_property DATAPATH_NET_DELAY $p] [get_property SKEW $p] [get_property UNCERTAINTY $p] [expr {$mf-1}] [xy $s] [xy $e] $s $e] " "]
}
close $out
puts "DETAIL_DONE"
exit
