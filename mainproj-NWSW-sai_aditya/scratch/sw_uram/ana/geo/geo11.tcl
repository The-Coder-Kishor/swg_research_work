# Read-only: per-cell placement of every array, other-kernel and shell site occupancy, near-critical kernel paths.
open_checkpoint $::env(DCP)
set od $::env(OD)
set all [get_cells -hier -filter {PRIMITIVE_LEVEL == LEAF}]
set refs [get_property REF_NAME $all]
set locs [get_property LOC $all]
set fc [open "|gzip -c > $od/cells.txt.gz" w]
array set kfor {}
array set sfor {}
foreach c $all r $refs l $locs {
    if {[regexp {units\[(\d+)\]\.u/(.*)$} $c -> u rel]} {
        puts $fc "$u $rel $r $l"
    } elseif {$l ne ""} {
        if {[string match "*sw_kernel_1/*" $c]} {
            if {[info exists kfor($l)]} { incr kfor($l) } else { set kfor($l) 1 }
        } else {
            if {[info exists sfor($l)]} { incr sfor($l) } else { set sfor($l) 1 }
        }
    }
}
close $fc
set ff [open $od/kforeign.txt w]
foreach s [array names kfor] { puts $ff "$s $kfor($s)" }
close $ff
set ff [open $od/sforeign.txt w]
foreach s [array names sfor] { puts $ff "$s $sfor($s)" }
close $ff
puts "GEO cells done [llength $all]"; flush stdout
set ss [get_sites -filter {SITE_TYPE =~ SLICE* || SITE_TYPE =~ URAM* || SITE_TYPE =~ RAMB36* || SITE_TYPE =~ RAMB18*}]
set fs [open "|gzip -c > $od/sites.txt.gz" w]
foreach s $ss t [get_property SITE_TYPE $ss] x [get_property RPM_X $ss] y [get_property RPM_Y $ss] cr [get_property CLOCK_REGION $ss] sl [get_property SLR_INDEX $ss] pr [get_property IS_USED $ss] { puts $fs "$s $t $x $y $cr $sl $pr" }
close $fs
puts "GEO sites done"; flush stdout
set paths [get_timing_paths -setup -slack_lesser_than 0.1 -max_paths 100000 -nworst 1 -unique_pins]
set out [open "|gzip -c > $od/paths.txt.gz" w]
foreach p $paths {
    if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue
    puts $out [join [list [get_property SLACK $p] [get_property LOGIC_LEVELS $p] [get_property DATAPATH_DELAY $p] [get_property DATAPATH_LOGIC_DELAY $p] [get_property DATAPATH_NET_DELAY $p] [get_property SKEW $p] [get_property STARTPOINT_PIN $p] [get_property ENDPOINT_PIN $p]] " "]
}
close $out
puts "GEO_DONE"
exit
