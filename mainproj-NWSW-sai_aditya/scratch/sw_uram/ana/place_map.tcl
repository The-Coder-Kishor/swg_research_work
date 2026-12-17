# per-array placement map of a routed checkpoint
open_checkpoint $::env(DCP)
set out [open $::env(OUT) w]
puts $out "unit slr_cells(0/1) xmin xmax ymin ymax xmed ymed ncells uram_xy pe0_xy pe12_xy pe24_xy"
set base level0_i/ulp/sw_kernel_1/inst/core/core
proc xy {c} {
    set l [get_property LOC $c]
    if {[regexp {SLICE_X(\d+)Y(\d+)} $l -> x y]} { return [list $x $y] }
    return {}
}
proc centroid {cells} {
    set sx 0; set sy 0; set n 0
    foreach c $cells {
        set p [xy $c]
        if {$p ne {}} { incr sx [lindex $p 0]; incr sy [lindex $p 1]; incr n }
    }
    if {$n == 0} { return "na" }
    return "[expr {$sx/$n}],[expr {$sy/$n}]"
}
set NU [llength [get_cells -quiet $base/units[*].u]]
for {set i 0} {$i < $NU} {incr i} {
    set cells [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/*" -regexp 0]
    set cells [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/*" ]
    set xs {}; set ys {}; set s0 0; set s1 0
    foreach c $cells {
        set p [xy $c]
        if {$p eq {}} continue
        lappend xs [lindex $p 0]; lappend ys [lindex $p 1]
        if {[lindex $p 1] < 300} {incr s0} else {incr s1}
    }
    set xs [lsort -integer $xs]; set ys [lsort -integer $ys]
    set n [llength $xs]
    if {$n == 0} continue
    set u [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/uram.ram_reg*"]
    set uxy {}
    foreach c $u { lappend uxy [get_property LOC $c] }
    set pe0 [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/chain/g\[0\].*"]
    set pe12 [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/chain/g\[12\].*"]
    set pe24 [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/chain/g\[24\].*"]
    puts $out "$i $s0/$s1 [lindex $xs 0] [lindex $xs end] [lindex $ys 0] [lindex $ys end] [lindex $xs [expr {$n/2}]] [lindex $ys [expr {$n/2}]] $n [join $uxy ,] [centroid $pe0] [centroid $pe12] [centroid $pe24]"
}
close $out
exit
