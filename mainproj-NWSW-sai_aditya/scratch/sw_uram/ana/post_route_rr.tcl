# Post-route hook for the rtl10 build.
# 1. measure kernel-clock timing, 2. re-route the nets of near-critical kernel paths with -tns_cleanup
# (measured on the 333 MHz checkpoint: worst -0.145 -> -0.091, negative endpoints 954 -> 386),
# 3. make sure everything is routed, 4. measure again, 5. the original diagnostic reports.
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
if {[catch {
    kpop before_reroute
    report_timing_summary -max_paths 5 -file $d/timing_summary_pre_rr.rpt
    set paths [get_timing_paths -setup -slack_lesser_than 0.15 -max_paths 100000 -nworst 1 -unique_pins]
    array set seen {}
    set nets {}
    foreach p $paths {
        if {[get_property ENDPOINT_CLOCK $p] ne "clk_kernel_00_unbuffered_net"} continue
        foreach n [get_nets -quiet -of_objects $p] {
            set nm [get_property NAME $n]
            if {[info exists seen($nm)]} continue
            set seen($nm) 1
            if {[get_property TYPE $n] ne "SIGNAL"} continue
            lappend nets $n
        }
    }
    puts "RRHOOK nets_to_reroute [llength $nets]"
    if {[llength $nets] > 0} {
        if {[catch {route_design -unroute -nets $nets} m]} { puts "RRHOOK UNROUTE_ERROR $m" }
        if {[catch {route_design -tns_cleanup} m]} { puts "RRHOOK ROUTE_ERROR $m" }
    }
} m]} { puts "RRHOOK HOOK_ERROR $m" }
# never leave the design partly routed
set rs [report_route_status -return_string]
if {([regexp {routing errors\.*\s*:\s*(\d+)} $rs -> nerr] && $nerr > 0) || ([regexp {some unrouted pins\.*\s*:\s*(\d+)} $rs -> nun] && $nun > 0)} {
    puts "RRHOOK incomplete routing after reroute, running route_design"
    catch {route_design} m
}
catch {kpop after_reroute}
report_timing_summary -max_paths 5 -file $d/timing_summary.rpt
report_timing -max_paths 40 -nworst 1 -unique_pins -setup -file $d/worst40.rpt
report_route_status -file $d/route_status.rpt
report_design_analysis -congestion -file $d/congestion.rpt
report_utilization -slr -file $d/slr.rpt
write_checkpoint -force $d/routed.dcp
report_clocks -file $d/clocks.rpt
