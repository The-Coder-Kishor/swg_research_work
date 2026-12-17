open_checkpoint $::env(DCP)
set out [open $::env(OUT) w]
puts $out "## clock regions: name slr row col slices uram ramb36 dsp"
foreach cr [lsort [get_clock_regions]] {
    set s [llength [get_sites -quiet -of_objects $cr -filter {SITE_TYPE =~ SLICE*}]]
    set u [llength [get_sites -quiet -of_objects $cr -filter {SITE_TYPE == URAM288}]]
    set r [llength [get_sites -quiet -of_objects $cr -filter {SITE_TYPE == RAMB36}]]
    set d [llength [get_sites -quiet -of_objects $cr -filter {SITE_TYPE == DSP48E2}]]
    puts $out "CR $cr [get_property ROW_INDEX $cr] [get_property COLUMN_INDEX $cr] $s $u $r $d"
}
puts $out "## pblocks"
foreach pb [get_pblocks] {
    puts $out "PB $pb [get_property GRID_RANGES $pb]"
}
puts $out "## slr"
foreach sl [get_slrs] { puts $out "SLR $sl" }
puts $out "## array position by clock region (pe12 of each unit)"
set base level0_i/ulp/sw_kernel_1/inst/core/core
for {set i 0} {$i < 100} {incr i} {
    set c [lindex [get_cells -quiet -hier -filter "NAME =~ $base/units\[$i\].u/arr/chain/g\[12\].next_pe.pe/*" ] 0]
    if {$c eq ""} continue
    set st [get_sites -quiet [get_property LOC $c]]
    if {$st eq ""} continue
    puts $out "ARR $i [get_property CLOCK_REGION $st]"
}
puts $out "## non-array kernel parts"
foreach n {grp.cap* wcap* axis* s2mm* mm2s*} {
    foreach c [lrange [get_cells -quiet -hier -filter "NAME =~ *$n" ] 0 2] {
        set l [get_property LOC $c]; if {$l ne ""} { puts $out "PART $c $l" }
    }
}
foreach c [get_cells -quiet -hier -filter {NAME =~ level0_i/ulp/nw_mm2s_1/* || NAME =~ level0_i/ulp/mm2s_1/* || NAME =~ level0_i/ulp/s2mm_1/*}] {
    set st [get_sites -quiet [get_property LOC $c]]
    if {$st ne ""} { puts $out "MOVER [get_property CLOCK_REGION $st]" }
}
close $out
exit
