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
# 2026-11-10 diagnostics (notes/research/FPGA_METHODS.md 4.1, FINDINGS2 Q3): congestion vs long-route, fanout, QoR.
catch { report_design_analysis -congestion -complexity -timing -max_paths 50 -file $o/design_analysis_routed.rpt }
catch { report_high_fanout_nets -timing -load_types -max_nets 30 -file $o/high_fanout_routed.rpt }
catch { report_control_sets -verbose -file $o/control_sets_routed.rpt }
catch { report_qor_suggestions -file $o/qor_suggestions_routed.rpt }
if {[info exists ::env(SAVE_DCP)] && $::env(SAVE_DCP) == 1} { catch { write_checkpoint -force $o/routed.dcp } }
