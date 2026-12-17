# Stamping stage 2: copy template array T onto target arrays on a routed checkpoint, then let Vivado
# place and route whatever is left, and measure every array before and after.
# env:
#   DCP      routed checkpoint
#   T        template unit index
#   TARGETS  space-separated target unit indices
#   MODE     stamp        copy placement (with LUT pin mapping) and routing of internal nets
#            stamp_place  copy placement only, the router routes the target nets
#            ctrl         same cells unplaced and same sites cleared, Vivado places them (control)
#   MD       directory holding map_<K>.txt from stamp_mkmap.py
#   OUT      optional checkpoint to write at the end
open_checkpoint $::env(DCP)
set base level0_i/ulp/sw_kernel_1/inst/core/core
set T $::env(T)
set targets $::env(TARGETS)
set mode $::env(MODE)
set md $::env(MD)
proc upre {u} { global base; return "$base/units\[$u\].u/arr/" }

# ---------- bucket array cells per unit (names do not change during the run) ----------
array set chn {}
array set arrc {}
foreach c [get_cells -hier -filter {PRIMITIVE_LEVEL == LEAF}] {
    if {[regexp {units\[(\d+)\]\.u/arr/(.*)$} $c -> u rel]} {
        lappend arrc($u) $c
        if {[string match "chain/*" $rel]} { lappend chn($u) $c }
    }
}

proc arrw {u} {
    global chn
    set ch [get_cells $chn($u)]
    set p [get_timing_paths -quiet -setup -from $ch -to $ch -max_paths 1]
    set n [llength [get_timing_paths -quiet -setup -from $ch -to $ch -max_paths 5000 -nworst 1 -unique_pins -slack_lesser_than 0]]
    if {$p eq ""} { return "NA $n" }
    return "[get_property SLACK $p] $n"
}
proc measure {tag} {
    global chn
    foreach u [lsort -integer [array names chn]] { puts "S2 $tag unit $u [arrw $u]" }
    set paths [get_timing_paths -setup -slack_lesser_than 0 -max_paths 100000 -nworst 1 -unique_pins]
    set n 0; set w 1e9; set tns 0.0
    foreach p $paths {
        if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue
        incr n; set s [get_property SLACK $p]
        if {$s < $w} { set w $s }
        set tns [expr {$tns + $s}]
    }
    puts "S2 $tag kernel worst $w negative_endpoints $n tns $tns"
    flush stdout
}

measure before

# ---------- template LUT pin mapping and internal routes ----------
set tp [upre $T]
set tl [string length $tp]
array set lock {}
array set troute {}
if {$mode ne "ctrl"} {
    foreach c $arrc($T) {
        if {![string match "LUT*" [get_property REF_NAME $c]]} continue
        set m {}
        foreach p [get_pins -quiet -of_objects $c -filter {DIRECTION == IN}] {
            set bp [get_bel_pins -quiet -of_objects $p]
            if {$bp ne ""} { lappend m "[get_property REF_PIN_NAME $p]:[lindex [split [lindex $bp 0] /] end]" }
        }
        if {[llength $m]} { set lock([string range $c $tl end]) [join $m " "] }
    }
    puts "S2 template LUTs with pin mapping [array size lock]"
}
if {$mode eq "stamp"} {
    set nint 0
    foreach n [get_nets -quiet -of_objects [get_cells $arrc($T)]] {
        if {[get_property TYPE $n] ne "SIGNAL"} continue
        set lp [get_pins -quiet -leaf -of_objects $n]
        set ok 1; set drv ""
        foreach p $lp {
            if {[string first $tp $p] != 0} { set ok 0; break }
            if {[get_property DIRECTION $p] eq "OUT"} { set drv $p }
        }
        if {!$ok || $drv eq ""} continue
        set r [get_property ROUTE $n]
        if {$r eq ""} continue
        set troute([string range $drv $tl end]) $r
        incr nint
    }
    puts "S2 template internal routed nets [array size troute]"
}
flush stdout

# ---------- per target: unplace, clear destination sites, place ----------
array set tmap {}
foreach K $targets {
    set kp [upre $K]
    set f [open $md/map_$K.txt r]
    set plist {}; set dsts {}; set kcells {}; set nlock 0
    array unset tmap
    while {[gets $f line] >= 0} {
        lassign $line trel krel site bel
        set tmap($trel) $krel
        # cell BEL property reads like SLICEL.AFF; place_cell wants SITE/AFF
        lappend plist "$kp$krel" "$site/[lindex [split $bel .] end]"
        lappend dsts $site
        lappend kcells "$kp$krel"
    }
    close $f
    set dsts [lsort -unique $dsts]
    set occ {}
    foreach c [get_cells -quiet -of_objects [get_sites $dsts]] { if {[string first $kp $c] != 0} { lappend occ $c } }
    set fixedocc [get_cells -quiet $occ -filter {IS_LOC_FIXED == 1}]
    puts "S2 target $K mapped [expr {[llength $plist] / 2}] dest_sites [llength $dsts] other_cells_in_dest_sites [llength $occ] of_which_fixed [llength $fixedocc]"
    if {[catch {unplace_cell [get_cells $arrc($K)]} m]} { puts "S2 UNPLACE_TARGET_ERROR $K $m" }
    if {[llength $occ] && [catch {unplace_cell [get_cells $occ]} m]} { puts "S2 UNPLACE_OCC_ERROR $K $m" }
    if {$mode ne "ctrl"} {
        # LUT pin mapping copied from the template
        foreach trel [array names tmap] {
            if {[info exists lock($trel)]} {
                if {![catch {set_property LOCK_PINS $lock($trel) [get_cells "$kp$tmap($trel)"]}]} { incr nlock }
            }
        }
        set placed 0; set failed 0
        if {[catch {place_cell $plist} m]} {
            puts "S2 bulk place failed for $K, placing one by one: [string range $m 0 200]"
            foreach {kc sb} $plist { if {[catch {place_cell $kc $sb}]} { incr failed } else { incr placed } }
        } else { set placed [expr {[llength $plist] / 2}] }
        set nfix 0
        foreach kc $kcells {
            if {![catch {set_property IS_BEL_FIXED 1 [get_cells $kc]; set_property IS_LOC_FIXED 1 [get_cells $kc]}]} { incr nfix }
        }
        puts "S2 target $K placed $placed failed $failed fixed $nfix lock_pins_set $nlock"
    }
    flush stdout
    # routing copy
    if {$mode eq "stamp"} {
        set rok 0; set rfail 0; set rmiss 0
        foreach drel [array names troute] {
            set cellrel [file dirname $drel]; set pin [file tail $drel]
            if {![info exists tmap($cellrel)]} { incr rmiss; continue }
            set kpin [get_pins -quiet "$kp$tmap($cellrel)/$pin"]
            if {$kpin eq ""} { incr rmiss; continue }
            set kn [get_nets -quiet -of_objects $kpin]
            if {$kn eq ""} { incr rmiss; continue }
            if {[catch {set_property ROUTE $troute($drel) $kn}]} { incr rfail } else { incr rok }
        }
        puts "S2 target $K routes copied $rok failed $rfail unmapped $rmiss"
        flush stdout
    }
}

# ---------- finish: Vivado places and routes the rest ----------
if {[catch {place_design} m]} { puts "S2 PLACE_ERROR [string range $m 0 300]" }
if {[catch {route_design} m]} { puts "S2 ROUTE_ERROR [string range $m 0 300]" }
set rs [report_route_status -return_string]
foreach l [split $rs "\n"] { if {[regexp {routing errors|unrouted|fully routed} $l]} { puts "S2 route_status $l" } }
measure after
if {[info exists ::env(OUT)] && $::env(OUT) ne ""} { write_checkpoint -force $::env(OUT) }
puts "S2_DONE"
exit
