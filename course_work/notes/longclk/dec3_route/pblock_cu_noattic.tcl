# pblock_cu_noattic.tcl (2026-11-22, notes/longclk/dec3_route/ROUTING.md): NW-long DEC3 chip 132277 failed routing in the
# SLR0 "attic" CLOCKREGION_X6Y0:X7Y0 (dynamic strip below the static DMA/HIF, no kernel RAMB there): 72 % of overlapped
# nodes, CU1 B1/B2 AlignFillChase cut across X5Y0/X6Y0/X7Y0. Fix: ONE pblock holding the WHOLE CU cells (all 5), = the
# parent pblock_dynamic_region minus the excluded attic(s). Not a fill-only pblock: short4 131033 died with VPL 30-487
# because unconstrained logic filled a fill-only pblock first. Platform ulp logic (hmss_0, ucs, regslices) stays free and
# may use the attic. Exclusion list from env PB_EXCL (default: SLR0 attic only).
# Hook: RW_PBLOCK_TCL (run.impl_1.STEPS.OPT_DESIGN.TCL.PRE).
set excl {CLOCKREGION_X6Y0:CLOCKREGION_X7Y0}
if {[info exists ::env(PB_EXCL)] && $::env(PB_EXCL) ne ""} { set excl $::env(PB_EXCL) }
set par [get_pblocks -quiet pblock_dynamic_region]
if {[llength $par] != 1} { error "pblock_cu_noattic: pblock_dynamic_region not found" }
set pb [create_pblock pblock_cu_noattic]
resize_pblock $pb -add [get_property GRID_RANGES $par]
resize_pblock $pb -remove $excl
set_property PARENT $par $pb
set cus [lsort [get_cells -quiet -filter {IS_PRIMITIVE == 0} level0_i/ulp/seq_align_multiple_static_*]]
if {[llength $cus] == 0} { error "pblock_cu_noattic: no CUs found" }
add_cells_to_pblock $pb $cus
puts "pblock_cu_noattic: $pb CUs=[llength $cus] excl=$excl parent=[get_property PARENT $pb] grid=[get_property GRID_RANGES $pb]"
