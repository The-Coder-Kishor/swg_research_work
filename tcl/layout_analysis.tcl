# Layout analysis of a routed checkpoint, for the report (reports/swg_report.html).
#   TCL=tcl/layout_analysis.tcl TCL_ARGS="<routed.dcp> <outdir>" sbatch slurm/vivado_tcl.sh
# Writes into <outdir>:
#   sites.csv      device grid: RPM bin -> capacity per site type (SLICE/RAMB/DSP/URAM/HBM-adjacent), clock region, SLR
#   cells.csv      placed primitive counts per (group, kind, bin)   group = cuN/<module> | hmss | shell | ulp_other
#   cr.csv         clock region -> RPM bounding box, SLR
#   bbox.csv       per group: cell counts, RPM bounding box, centroid, clock regions spanned, SLRs
#   paths.csv      worst 2000 setup paths: slack, delay, levels, fanout, start/end group + RPM location
#   util_slr.rpt, design_analysis.rpt, clock_util.rpt, timing_summary.rpt
# All work runs inside procs: in Vivado's Tcl every read of a large *global* variable costs a full copy
# (probe R1c: one lindex on a 1.4 M-element global list took ~190 ms), which made the per-cell loop take hours.
lassign $argv dcp out
file mkdir $out
set PF [open $out/progress.txt w]
proc group_of {n} {
    if {[regexp {seq_align_multiple_static_(\d+)/inst/(.*)$} $n -> cu rest]} {
        foreach m {FillTask_\d+_U0 WalkTask_\d+_U0 WalkTask_U0 LoaderQ\w*_U0 LoaderR\w*_U0 Gather\w*_U0 AxiW\w*_U0 Loader\w*_U0 Walk\w*_U0 Fill\w*_U0} {
            if {[regexp "($m)" $rest -> mm]} { regsub {_U0$} $mm {} mm; return "cu$cu/$mm" }
        }
        if {[regexp {m_axi_(gmem\d)} $rest -> g]} { return "cu$cu/maxi_$g" }
        return "cu$cu/ctrl_other"
    }
    if {[string match *ulp/hmss_0* $n]} { return hmss }
    if {[string match *level0_i/blp* $n]} { return shell }
    if {[string match *level0_i/ulp* $n]} { return ulp_other }
    return top_other
}
proc kind_of {r} {
    switch -glob -- $r {
        RAMB36* { return RAMB36 } RAMB18* { return RAMB18 } URAM* { return URAM } DSP* { return DSP }
        LUT* { return LUT } FD* { return FF } SRL* { return SRL } RAM* { return LUTRAM } CARRY* { return CARRY }
        MUXF* { return MUXF } default { return OTHER }
    }
}
proc prog {m} { global PF; puts $PF "[clock format [clock seconds] -format %H:%M:%S] $m"; flush $PF }

proc main {dcp out} {
    global PF
    file mkdir $out
    prog "open checkpoint"
    open_checkpoint $dcp
    set BIN 8   ;# RPM units per bin (both axes)


    # --- device grid -----------------------------------------------------------------------------------------------------
    prog "grid"
    set sites [get_sites -filter {SITE_TYPE =~ SLICE* || SITE_TYPE =~ RAMB36* || SITE_TYPE =~ RAMB18* || SITE_TYPE == DSP48E2 || SITE_TYPE == URAM288 || SITE_TYPE =~ HBM*}]
    set st [get_property SITE_TYPE $sites]; set rx [get_property RPM_X $sites]; set ry [get_property RPM_Y $sites]
    set crs [get_property CLOCK_REGION $sites]
    set cap [dict create]; set crbox [dict create]; set binslr [dict create]
    set i 0
    set sitepos [dict create]
    foreach s $sites t $st x $rx y $ry c $crs {
        dict set sitepos $s [list $x $y $c]
        set bx [expr {$x / $BIN}]; set by [expr {$y / $BIN}]
        switch -glob -- $t { SLICE* {set k SLICE} RAMB36* {set k RAMB36} DSP* {set k DSP} URAM* {set k URAM} HBM* {set k HBM} default {set k OTHER} }
        dict incr cap "$bx,$by,$k"
        if {[dict exists $crbox $c]} {
            lassign [dict get $crbox $c] a b cc d
            dict set crbox $c [list [expr {min($a,$x)}] [expr {min($b,$y)}] [expr {max($cc,$x)}] [expr {max($d,$y)}]]
        } else { dict set crbox $c [list $x $y $x $y] }
        if {![dict exists $binslr "$bx,$by"]} { dict set binslr "$bx,$by" $c }
        incr i
    }
    set f [open $out/sites.csv w]; puts $f "bx,by,kind,count,cr"
    dict for {k v} $cap { lassign [split $k ,] bx by t; puts $f "$bx,$by,$t,$v,[dict get $binslr $bx,$by]" }
    close $f
    set f [open $out/cr.csv w]; puts $f "cr,x0,y0,x1,y1,slr"
    dict for {c b} $crbox {
        set sl [get_property SLR_INDEX [get_slrs -of [get_clock_regions $c]]]
        puts $f "$c,[join $b ,],$sl"
    }
    close $f

    # --- placed cells ----------------------------------------------------------------------------------------------------
    prog "cells query"
    set cells [get_cells -hier -filter {IS_PRIMITIVE && STATUS != UNPLACED && PRIMITIVE_LEVEL != INTERNAL}]
    set nm [get_property NAME $cells]; set rf [get_property REF_NAME $cells]
    set loc [get_property LOC $cells]
    set rpm $sitepos
    prog "cells: [llength $cells] primitives, binning"
    set cnt [dict create]; set gb [dict create]; set gcr [dict create]
    set gcache [dict create]
    set ii 0
    foreach n $nm r $rf l $loc {
        if {[incr ii] % 200000 == 0} { prog "binned $ii" }
        if {$l eq "" || ![dict exists $rpm $l]} continue
        # hierarchy prefix (drop leaf) for the cache
        set p [file dirname $n]
        if {[dict exists $gcache $p]} { set g [dict get $gcache $p] } else { set g [group_of $n]; dict set gcache $p $g }
        lassign [dict get $rpm $l] x y c
        set k [kind_of $r]
        dict incr cnt "$g,$k,[expr {$x/$BIN}],[expr {$y/$BIN}]"
        if {[dict exists $gb $g]} {
            lassign [dict get $gb $g] n0 sx sy a b cc d
            dict set gb $g [list [incr n0] [expr {$sx+$x}] [expr {$sy+$y}] [expr {min($a,$x)}] [expr {min($b,$y)}] [expr {max($cc,$x)}] [expr {max($d,$y)}]]
        } else { dict set gb $g [list 1 $x $y $x $y $x $y] }
        dict set gcr $g $c 1
    }
    set f [open $out/cells.csv w]; puts $f "group,kind,bx,by,count"
    dict for {k v} $cnt { puts $f "$k,$v" }
    close $f
    set f [open $out/bbox.csv w]; puts $f "group,cells,cx,cy,x0,y0,x1,y1,ncr,crs"
    dict for {g b} $gb {
        lassign $b n0 sx sy a bb c d
        set crl [lsort [dict keys [dict get $gcr $g]]]
        puts $f "$g,$n0,[expr {$sx/double($n0)}],[expr {$sy/double($n0)}],$a,$bb,$c,$d,[llength $crl],[join $crl { }]"
    }
    close $f

    # --- worst setup paths ----------------------------------------------------------------------------------------------
    prog "paths"
    set f [open $out/paths.csv w]; puts $f "slack,delay,datapath,levels,maxfanout,sg,eg,sx,sy,ex,ey,start,end"
    foreach p [get_timing_paths -setup -max_paths 2000 -nworst 1 -unique_pins -group [get_clocks clk_kernel_00_unbuffered_net]] {
        set sp [get_property STARTPOINT_PIN $p]; set ep [get_property ENDPOINT_PIN $p]
        set sc [get_cells -of $sp]; set ec [get_cells -of $ep]
        set sl [get_sites -quiet -of $sc]; set el [get_sites -quiet -of $ec]
        if {$sl eq "" || $el eq ""} continue
        set fo 0
        foreach nn [get_nets -quiet -of $p] { set fo [expr {max($fo, [get_property FLAT_PIN_COUNT $nn] - 1)}] }
        puts $f "[get_property SLACK $p],[get_property DATAPATH_DELAY $p],[get_property DATAPATH_DELAY $p],[get_property LOGIC_LEVELS $p],$fo,[group_of [get_property NAME $sc]],[group_of [get_property NAME $ec]],[get_property RPM_X $sl],[get_property RPM_Y $sl],[get_property RPM_X $el],[get_property RPM_Y $el],[get_property NAME $sp],[get_property NAME $ep]"
    }
    close $f

    prog "reports"
    report_utilization -slr -file $out/util_slr.rpt
    report_design_analysis -congestion -complexity -timing -max_paths 100 -file $out/design_analysis.rpt
    report_clock_utilization -file $out/clock_util.rpt
    report_timing_summary -max_paths 10 -file $out/timing_summary.rpt
    prog "done"
    puts "LAYOUT_DONE $out"
}
main $dcp $out
