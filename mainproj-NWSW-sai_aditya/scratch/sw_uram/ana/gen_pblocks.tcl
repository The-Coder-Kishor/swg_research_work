# Build a pblock script (place_pb.tcl) from an already-routed checkpoint.
# For each array and each group of GP processing elements, take the slice
# locations the placer used, trim the scattered outliers (10th to 90th
# percentile in x and y), grow the box until it holds the group at about
# DENS cells per slice, and write a soft pblock (no exclusive, no routing
# restriction). The next build then has to keep each group compact.
# env: DCP, OUT, GP (PEs per group, default 5), DENS (cells per slice, default 6)
open_checkpoint $::env(DCP)
set GP 5
if {[info exists ::env(GP)]} { set GP $::env(GP) }
set DENS 6.0
if {[info exists ::env(DENS)]} { set DENS $::env(DENS) }
set base level0_i/ulp/sw_kernel_1/inst/core/core
set out [open $::env(OUT) w]
proc xy {c} {
    set l [get_property LOC $c]
    if {[regexp {SLICE_X(\d+)Y(\d+)} $l -> x y]} { return [list $x $y] }
    return {}
}
proc pct {l p} {
    set n [llength $l]
    set i [expr {int($p * ($n - 1))}]
    return [lindex $l $i]
}
set NU [llength [get_cells -quiet $base/units[*].u]]
set ng 0
for {set i 0} {$i < $NU} {incr i} {
    for {set g 0} {$g < 25} {incr g $GP} {
        set cells {}
        for {set k $g} {$k < $g + $GP && $k < 25} {incr k} {
            foreach c [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/chain/g\[$k\].*"] { lappend cells $c }
        }
        set xs {}; set ys {}
        foreach c $cells {
            set p [xy $c]
            if {$p eq {}} continue
            lappend xs [lindex $p 0]; lappend ys [lindex $p 1]
        }
        set n [llength $xs]
        if {$n < 10} continue
        set xs [lsort -integer $xs]; set ys [lsort -integer $ys]
        set x0 [pct $xs 0.10]; set x1 [pct $xs 0.90]
        set y0 [pct $ys 0.10]; set y1 [pct $ys 0.90]
        # area needed
        set need [expr {int($n / $DENS) + 1}]
        set w [expr {$x1 - $x0 + 1}]; set h [expr {$y1 - $y0 + 1}]
        while {$w * $h < $need} {
            if {$w <= $h} { incr w } else { incr h }
        }
        set cx [expr {($x0 + $x1) / 2}]; set cy [expr {($y0 + $y1) / 2}]
        set xa [expr {max(0, $cx - $w / 2)}]; set xb [expr {$xa + $w - 1}]
        set ya [expr {max(0, $cy - $h / 2)}]; set yb [expr {$ya + $h - 1}]
        puts $out "$i $g $xa $ya $xb $yb $n"
        incr ng
    }
}
close $out
puts "GEN: $NU units, $ng groups"
exit
