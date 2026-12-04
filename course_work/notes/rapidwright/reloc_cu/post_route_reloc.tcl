# post_route_reloc.tcl (2026-11-14): scripts/tcl/post_route.tcl reports + RW_SAVE_DCP=1 routed DCPs (full, ulp, ulp EDIF)
# + pblock utilization. Runs in impl_1 before auto-frequency scaling; writes into $::env(PRESCALE_OUT).
set o [expr {[info exists ::env(PRESCALE_OUT)] ? $::env(PRESCALE_OUT) : "."}]
file mkdir $o
catch { report_utilization -hierarchical -hierarchical_depth 6 -file $o/kernel_hier_util_routed.rpt }
catch { report_timing_summary -max_paths 10 -file $o/prescale_timing_summary_routed.rpt }
catch { report_timing -delay_type max -max_paths 30 -sort_by slack -file $o/prescale_worst_setup.rpt }
catch { report_timing -delay_type min -max_paths 10 -sort_by slack -file $o/prescale_worst_hold.rpt }
catch { report_clock_interaction -file $o/prescale_clock_interaction.rpt }
catch { report_design_analysis -congestion -complexity -timing -max_paths 50 -file $o/design_analysis_routed.rpt }
catch { foreach p [get_pblocks pblock_cu_reloc] { report_utilization -pblocks $p -file $o/pblock_cu_reloc_util.rpt } }
if {[info exists ::env(RW_SAVE_DCP)] && $::env(RW_SAVE_DCP) eq "1"} {
  catch { write_checkpoint -force $o/routed_prescale.dcp }
  catch { write_checkpoint -force -cell level0_i/ulp $o/ulp_routed_prescale.dcp }
  catch { write_edif -force -security_mode all -cell level0_i/ulp $o/ulp_routed_prescale.edf }
}
