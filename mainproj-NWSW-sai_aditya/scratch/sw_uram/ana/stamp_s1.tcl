# Stamping stage 1 (read-only). Dumps everything needed to choose a template array and to map it
# onto other arrays: per-array PE slack, every array cell's site/BEL/grid position, the site map,
# non-array occupancy, and connectivity of a few arrays for structural matching.
# env: DCP (checkpoint), OD (output directory), CONN (space-separated unit indices for the connectivity dump)
open_checkpoint $::env(DCP)
set base level0_i/ulp/sw_kernel_1/inst/core/core
set od $::env(OD)
file mkdir $od

# ---------- 1. all leaf cells in one pass ----------
set all [get_cells -hier -filter {PRIMITIVE_LEVEL == LEAF}]
set refs [get_property REF_NAME $all]
set locs [get_property LOC $all]
set bels [get_property BEL $all]
puts "S1 leaf cells [llength $all]"
flush stdout

set fc [open $od/cells.txt w]
array set foreign {}
array set chainnames {}
array set ncell {}
foreach c $all r $refs l $locs b $bels {
    if {[regexp {units\[(\d+)\]\.u/arr/(.*)$} $c -> u rel]} {
        puts $fc "$u $rel $r $l $b"
        if {[string match "chain/*" $rel]} { lappend chainnames($u) $c }
        if {[info exists ncell($u)]} { incr ncell($u) } else { set ncell($u) 1 }
    } elseif {$l ne ""} {
        if {[info exists foreign($l)]} { incr foreign($l) } else { set foreign($l) 1 }
    }
}
close $fc
set ff [open $od/foreign.txt w]
foreach s [array names foreign] { puts $ff "$s $foreign($s)" }
close $ff
puts "S1 array cells dumped for [array size ncell] arrays; sites with non-array cells [array size foreign]"
flush stdout

# ---------- 2. site map ----------
set ss [get_sites -filter {SITE_TYPE =~ SLICE* || SITE_TYPE =~ URAM*}]
set fs [open $od/sites.txt w]
foreach s $ss t [get_property SITE_TYPE $ss] x [get_property RPM_X $ss] y [get_property RPM_Y $ss] cr [get_property CLOCK_REGION $ss] {
    set tt [get_property TYPE [get_tiles -of_objects $s]]
    puts $fs "$s $t $x $y $cr $tt"
}
close $fs
puts "S1 sites dumped [llength $ss]"
flush stdout

# ---------- 3. per-array PE slack at the real constraint ----------
set fa [open $od/arrays.txt w]
foreach u [lsort -integer [array names chainnames]] {
    set ch [get_cells $chainnames($u)]
    set p [get_timing_paths -quiet -setup -from $ch -to $ch -max_paths 1]
    if {$p eq ""} { set w NA; set sk NA } else { set w [get_property SLACK $p]; set sk [get_property SKEW $p] }
    set neg [llength [get_timing_paths -quiet -setup -from $ch -to $ch -max_paths 5000 -nworst 1 -unique_pins -slack_lesser_than 0]]
    puts $fa "$u worst $w skew $sk neg_endpoints $neg cells $ncell($u)"
}
close $fa
puts "S1 per-array slack done"
flush stdout

# ---------- 4. connectivity of selected arrays (for structural matching if names do not map) ----------
foreach u $::env(CONN) {
    set fn [open $od/conn_$u.txt w]
    set cs [get_cells -hier -filter "NAME =~ $base/units\[$u\].u/arr/* && PRIMITIVE_LEVEL == LEAF"]
    foreach c $cs {
        set rel [string range $c [expr {[string first "/arr/" $c] + 5}] end]
        foreach ip [get_pins -quiet -of_objects $c -filter {DIRECTION == IN}] {
            set n [get_nets -quiet -of_objects $ip]
            if {$n eq ""} continue
            set d [get_pins -quiet -leaf -of_objects $n -filter {DIRECTION == OUT}]
            if {$d eq ""} { set dd "-" } else { set dd [lindex $d 0] }
            puts $fn "$rel [get_property REF_PIN_NAME $ip] $dd"
        }
    }
    close $fn
    puts "S1 conn dumped unit $u"
    flush stdout
}

exec gzip -f $od/cells.txt $od/sites.txt
puts "S1_DONE"
exit
