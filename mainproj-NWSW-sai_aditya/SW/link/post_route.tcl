# Post-route hook for the sw13 builds (rtl13). No net re-route (on r13 it made the worst path
# worse, -0.373 -> -0.406). Instead post-route phys_opt, which only commits timing-improving changes.
set d $::env(NWDIAG)
file mkdir $d
proc kpop {tag} {
    set paths [get_timing_paths -setup -slack_lesser_than 0.15 -max_paths 100000 -nworst 1 -unique_pins]
    set n 0; set neg 0; set w 1e9; set tns 0.0
    foreach p $paths {
        if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue
        incr n
        set s [get_property SLACK $p]
        if {$s < $w} { set w $s }
        if {$s < 0} { incr neg; set tns [expr {$tns + $s}] }
    }
    puts "RRHOOK $tag kernel_worst $w endpoints_below_0.15 $n negative $neg tns $tns"
    flush stdout
}
catch {kpop after_route}
report_timing_summary -max_paths 5 -file $d/timing_summary_pre_po.rpt
if {[catch {phys_opt_design -directive AggressiveExplore} m]} { puts "RRHOOK PHYSOPT_ERROR $m" }
set rs [report_route_status -return_string]
if {([regexp {routing errors\.*\s*:\s*(\d+)} $rs -> nerr] && $nerr > 0) || ([regexp {some unrouted pins\.*\s*:\s*(\d+)} $rs -> nun] && $nun > 0)} {
    puts "RRHOOK incomplete routing after phys_opt, running route_design"
    catch {route_design} m
}
catch {kpop after_physopt}
report_timing_summary -max_paths 5 -file $d/timing_summary.rpt
report_timing -max_paths 40 -nworst 1 -unique_pins -setup -file $d/worst40.rpt
report_route_status -file $d/route_status.rpt
report_design_analysis -congestion -file $d/congestion.rpt
report_utilization -slr -file $d/slr.rpt
write_checkpoint -force $d/routed.dcp
report_clocks -file $d/clocks.rpt
