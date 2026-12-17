# Pre-placement hook: constrain each array's logic to its own rectangle.
# env: PBFILE (lines: unit x0 y0 x1 y1). URAM cells are left free.
set base level0_i/ulp/sw_kernel_1/inst/core/core
set f [open $::env(PBFILE) r]
set n 0
while {[gets $f line] >= 0} {
    if {[string index $line 0] eq "#"} continue
    lassign $line u x0 y0 x1 y1
    set pb [create_pblock pb_arr$u]
    resize_pblock $pb -add "SLICE_X${x0}Y${y0}:SLICE_X${x1}Y${y1}"
    set cells [get_cells -quiet -hier -filter "NAME =~ $base/units\[$u\].u/arr/* && PRIMITIVE_LEVEL == LEAF && REF_NAME !~ URAM* && REF_NAME !~ RAMB*"]
    if {[llength $cells]} { add_cells_to_pblock $pb $cells }
    set_property IS_SOFT true $pb
    incr n
}
close $f
puts "APPLY_PB: $n pblocks"
