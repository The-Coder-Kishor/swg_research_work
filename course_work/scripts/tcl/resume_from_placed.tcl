# resume_from_placed.tcl (2026-11-21, notes/flow/FAST_FLOW.md): raw-Vivado fallback for a link stopped at placement
# (scripts/link_xo.sh STOP_AT=place) when the v++ temp dir is gone (other node, scratch cleaned) so --from_step cannot be used.
# Usage: vivado -mode batch -source scripts/tcl/resume_from_placed.tcl -tclargs <placed.dcp> <out dir> [post_route hook tcl] [bit]
#   Routes, runs the optional post-route hook with PRESCALE_OUT=<out dir>, writes routed.dcp and, with "bit",
#   the partial bitstream of level0_i/ulp. Package with notes/rapidwright/reloc_cu/make_xclbin.sh
#   (needs a donor xclbin with the same connectivity; <MHz> from the post-route timing, as auto-frequency scaling is not run).
# NOTE: v++ runs auto-frequency scaling and its own post-route Tcl; this path does neither (clock is chosen by hand).
lassign $argv dcp out hook bit
file mkdir $out
set ::env(PRESCALE_OUT) $out
open_checkpoint $dcp
if {[catch {route_design} e]} { puts "RESUME ROUTE_DESIGN FAILED: $e" }
catch { report_route_status -file $out/route_status.rpt }
catch { report_timing_summary -max_paths 10 -file $out/timing_summary_routed.rpt }
if {$hook ne ""} { source $hook }
write_checkpoint -force $out/routed.dcp
if {$bit eq "bit"} {
  if {[catch { write_bitstream -force -cell level0_i/ulp $out/level0_i_ulp_partial.bit } e]} { puts "RESUME WRITE_BITSTREAM FAILED: $e" } else { puts "RESUME WRITE_BITSTREAM OK" }
}
