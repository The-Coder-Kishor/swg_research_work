open_checkpoint $::env(DCP)
set od $::env(OD)
set paths [get_timing_paths -setup -slack_lesser_than 0.1 -max_paths 100000 -nworst 1 -unique_pins]
set out [open "|gzip -c > $od/paths.txt.gz" w]
foreach p $paths {
    if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue
    puts $out [join [list [get_property SLACK $p] [get_property LOGIC_LEVELS $p] [get_property DATAPATH_DELAY $p] [get_property DATAPATH_LOGIC_DELAY $p] [get_property DATAPATH_NET_DELAY $p] [get_property SKEW $p] [get_property STARTPOINT_PIN $p] [get_property ENDPOINT_PIN $p]] " "]
}
close $out
puts "GEO_DONE"
exit
