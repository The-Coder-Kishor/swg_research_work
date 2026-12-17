# rtl_v12: the last NBRAM units keep their traceback memory in BRAM; keep them in the empty
# left columns of SLR1 (clock regions X0Y4..X1Y7: 384 RAMB18, about 11,000 free slices in the 120 build).
if {[info exists ::env(NBRAM)] && $::env(NBRAM) > 0} {
    set na $::env(NA); set nb $::env(NBRAM)
    set pb [create_pblock pb_bram_units]
    resize_pblock $pb -add {CLOCKREGION_X0Y4:CLOCKREGION_X1Y7}
    set cs {}
    set allu [get_cells -quiet -hier -filter {IS_PRIMITIVE == 0 && NAME =~ *sw_kernel_1/inst/core/core/units*.u}]
    foreach c $allu {
        if {[regexp {/core/core/units\[(\d+)\]\.u$} [get_property NAME $c] -> idx] && $idx >= $na - $nb && $idx < $na} {
            lappend cs $c
        }
    }
    puts "PBLK: unit cells found [llength $allu]"
    if {[llength $cs] != $nb} { puts "PBLK: WARNING matched [llength $cs] of $nb units" }
    if {[llength $cs] > 0} { add_cells_to_pblock $pb $cs }
    set leaf [get_cells -quiet -hier -filter {PRIMITIVE_LEVEL == LEAF && PBLOCK =~ *pb_bram_units}]
    set rb [filter -quiet $leaf {REF_NAME =~ RAMB18*}]
    set ur [filter -quiet $leaf {REF_NAME =~ URAM*}]
    puts "PBLK: units [expr {$na - $nb}]..[expr {$na - 1}] cells_matched [llength $cs] leaf_in_pblock [llength $leaf] ramb18 [llength $rb] uram [llength $ur]"
}
