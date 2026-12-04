# v++ post-route hook (run.impl_1.STEPS.ROUTE_DESIGN.TCL.POST): runs in impl_1 before auto-frequency scaling.
# Writes into $::env(PRESCALE_OUT) (absolute; v++ deletes its temp dir on success).
# Saves the kernel-level hierarchical utilization (RAMB18/RAMB36/URAM/LUTRAM split) and 250-MHz timing.
set o [expr {[info exists ::env(PRESCALE_OUT)] ? $::env(PRESCALE_OUT) : "."}]
file mkdir $o
catch { report_utilization -hierarchical -hierarchical_depth 6 -file $o/kernel_hier_util_routed.rpt }
catch { report_utilization -cells [get_cells -hier -filter {NAME =~ level0_i/ulp/seq_align_*} ] -file $o/kernel_cells_util_routed.rpt }
catch { report_timing_summary -max_paths 10 -file $o/prescale_timing_summary_routed.rpt }
catch { report_timing -delay_type max -max_paths 20 -sort_by slack -file $o/prescale_worst_setup.rpt }
catch { report_timing -delay_type min -max_paths 10 -sort_by slack -file $o/prescale_worst_hold.rpt }
catch { report_clock_interaction -file $o/prescale_clock_interaction.rpt }
# --- RapidWright support (proposed): keep the routed DCP, which v++ otherwise deletes on success.
# Enabled only when RW_SAVE_DCP=1 is exported by the build (default off => existing builds unchanged).
if {[info exists ::env(RW_SAVE_DCP)] && $::env(RW_SAVE_DCP) eq "1"} {
  catch { write_checkpoint -force $o/routed_prescale.dcp }
  catch { write_checkpoint -force -cell level0_i/ulp $o/ulp_routed_prescale.dcp }
  catch { write_edif -force -security_mode all -cell level0_i/ulp $o/ulp_routed_prescale.edf }
}
