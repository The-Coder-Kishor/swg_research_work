# post_place_gate.tcl (2026-11-21, notes/flow/FAST_FLOW.md): v++ hook `--linkhook.do_last vpl.impl.place_design,<this>`
# (used by scripts/link_xo.sh). Runs inside impl_1 right after place_design. Writes into $::env(PLACE_OUT) (absolute):
#   congestion_placed.rpt (report_design_analysis -congestion -complexity), placed.dcp only if PLACE_DCP=1,
#   timing_summary_placed.rpt, wns_placed.txt (one line per clock: "<clock> WNS <ns> period <ns>"), util_slr_placed.rpt, runme_impl.log.
set o [expr {[info exists ::env(PLACE_OUT)] ? $::env(PLACE_OUT) : "."}]
file mkdir $o
set t0 [clock seconds]
catch { report_design_analysis -congestion -complexity -file $o/congestion_placed.rpt }
catch { report_timing_summary -no_detailed_paths -file $o/timing_summary_placed.rpt }
catch { report_timing -delay_type max -max_paths 20 -sort_by slack -file $o/worst_setup_placed.rpt }
catch { report_utilization -slr -file $o/util_slr_placed.rpt }
if {[catch {
  set fh [open $o/wns_placed.txt w]
  set p [get_timing_paths -delay_type max -max_paths 1 -nworst 1]
  if {[llength $p]} { puts $fh "ALL WNS [get_property SLACK $p] [get_property GROUP $p]" }
  # only kernel / HBM clocks: a loop over all ~40 shell clocks took 18 min on the NK5 short4 design (131281)
  foreach c [get_clocks -quiet {clk_kernel* clk_out*kernel* hbm_aclk* *kernel_00* *kernel2_00*}] {
    set p [get_timing_paths -delay_type max -max_paths 1 -nworst 1 -group $c -quiet]
    if {[llength $p]} { puts $fh "$c WNS [get_property SLACK $p] period [get_property PERIOD $c]" }
  }
  close $fh
} err]} { catch { close $fh }; puts "post_place_gate.tcl: WNS block failed: $err" }
# v++ --to_step deletes _x/link on exit, so keep the impl run log (holds the Phase 4.3.1 placer table) and the run Tcl
catch { file copy -force [pwd]/runme.log $o/runme_impl.log }
catch { foreach f [glob -nocomplain [pwd]/*.tcl [pwd]/*.vdi] { file copy -force $f $o/ } }
# placed.dcp: v++ writes impl_1/level0_wrapper_placed.dcp itself (link_xo.sh copies it); PLACE_DCP=1 forces a write here
if {[info exists ::env(PLACE_DCP)] && $::env(PLACE_DCP) == 1} { catch { write_checkpoint -force $o/placed.dcp } }
puts "post_place_gate.tcl: reports in $o ([expr {[clock seconds]-$t0}] s)"
