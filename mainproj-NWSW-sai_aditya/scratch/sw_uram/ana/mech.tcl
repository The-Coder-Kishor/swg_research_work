# Read-only mechanics check for copying one array's placement+routing onto another.
open_checkpoint $::env(DCP)
set base level0_i/ulp/sw_kernel_1/inst/core/core
set T $::env(TPL)
# 1. ROUTE string format of a PE-internal net and a site's RPM properties
set c [get_cells -quiet $base/units\[$T\].u/arr/chain/g\[5\].next_pe.pe/v_o_reg\[0\]]
set net [get_nets -quiet -of_objects [get_pins -quiet -filter {DIRECTION == OUT} -of_objects $c]]
puts "MECH net $net"
puts "MECH ROUTE [string range [get_property ROUTE $net] 0 600]"
set st [get_sites -of_objects $c]
puts "MECH site $st RPM_X=[get_property -quiet RPM_X $st] RPM_Y=[get_property -quiet RPM_Y $st] tile=[get_tiles -of_objects $st] tiletype=[get_property TYPE [get_tiles -of_objects $st]] tileRow=[get_property -quiet ROW [get_tiles -of_objects $st]] tileCol=[get_property -quiet COLUMN [get_tiles -of_objects $st]]"
flush stdout
# debug: internal-net detection on the sample net
set lp [get_pins -quiet -leaf -of_objects $net]
puts "MECH dbg leafpins [llength $lp] cells [get_cells -quiet -of_objects $lp] type [get_property TYPE $net]"
set pat "$base/units\\\[$T\\\].u/arr/*"
puts "MECH dbg pattern $pat match [string match $pat [lindex [get_cells -quiet -of_objects $lp] 0]]"
# 2. every unit's URAM sites
array set uram {}
foreach uc [get_cells -hier -filter {REF_NAME =~ URAM288*}] {
    if {![regexp {units\[(\d+)\]} $uc -> u]} continue
    set s [get_sites -of_objects $uc]
    lappend uram($u) "$s:[get_property RPM_X $s]:[get_property RPM_Y $s]:[get_property -quiet CLOCK_REGION $s]"
}
foreach u [lsort -integer [array names uram]] { puts "MECH uram $u $uram($u)" }
flush stdout
# 3. site lookup by (type,RPM_X,RPM_Y) and tile type
array set byrpm {}
set ss [get_sites -filter {SITE_TYPE =~ SLICE* || SITE_TYPE =~ URAM*}]
foreach s $ss t [get_property SITE_TYPE $ss] x [get_property RPM_X $ss] y [get_property RPM_Y $ss] { set byrpm($t,$x,$y) $s }
puts "MECH sites indexed [array size byrpm]"
array set occ {}
set all [get_cells -hier -filter {PRIMITIVE_LEVEL == LEAF}]
foreach cl $all loc [get_property LOC $all] {
    if {$loc eq ""} continue
    if {[regexp {units\[(\d+)\]\.u/arr/} $cl -> u]} { set tag "A$u" } else { set tag X }
    if {![info exists occ($loc)] || [lsearch -exact $occ($loc) $tag] < 0} { lappend occ($loc) $tag }
}
puts "MECH occupancy built [array size occ]"
flush stdout
# template cells -> (site type, rpm, tile type)
set tcells [get_cells -hier -filter "NAME =~ $base/units\[$T\].u/arr/* && PRIMITIVE_LEVEL == LEAF"]
set tsites {}
foreach cl $tcells { set s [get_sites -quiet -of_objects $cl]; if {$s ne ""} { lappend tsites $s } }
set tsites [lsort -unique $tsites]
set tinfo {}
foreach s $tsites { lappend tinfo [list [get_property SITE_TYPE $s] [get_property RPM_X $s] [get_property RPM_Y $s] [get_property TYPE [get_tiles -of_objects $s]] $s] }
puts "MECH template $T cells [llength $tcells] sites [llength $tsites]"
set tu [lindex [lsort $uram($T)] 0]
set trx [lindex [split $tu :] 1]; set try [lindex [split $tu :] 2]
foreach u [lsort -integer [array names uram]] {
    if {$u == $T} continue
    set ku [lindex [lsort $uram($u)] 0]
    set kx [lindex [split $ku :] 1]; set ky [lindex [split $ku :] 2]
    set dx [expr {$kx - $trx}]; set dy [expr {$ky - $try}]
    set miss 0; set ttm 0; set foreign 0; set otharr 0
    foreach t $tinfo {
        lassign $t ty rx ry tt s
        set key "$ty,[expr {$rx+$dx}],[expr {$ry+$dy}]"
        if {![info exists byrpm($key)]} { incr miss; continue }
        set d $byrpm($key)
        if {[get_property TYPE [get_tiles -of_objects $d]] ne $tt} { incr ttm; continue }
        if {[info exists occ($d)]} {
            foreach g $occ($d) { if {$g eq "X"} { incr foreign } elseif {$g ne "A$u"} { incr otharr } }
        }
    }
    puts "MECH map $T->$u dx=$dx dy=$dy sites=[llength $tinfo] missing=$miss tiletype_mismatch=$ttm sites_with_nonarray_cells=$foreign sites_with_other_array=$otharr"
    flush stdout
}
puts "MECH_DONE"
exit
