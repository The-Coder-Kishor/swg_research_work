# Hard-block placement (hbp) step 1: export kernel hard blocks and candidate sites from a DCP.
# Usage: TCL=tcl/hbp_export.tcl TCL_ARGS="<dcp> <outdir> [cell_pattern]" sbatch slurm/vivado_tcl.sh
#   cell_pattern: glob on hierarchical cell names selecting the kernel (default *seq_align_multiple_static*;
#   use * for an out-of-context CU checkpoint).
# Writes <outdir>/cells.tsv   name ref site                                (kernel RAMB36E2/RAMB18E2/DSP48E2/URAM288)
#        <outdir>/casc.tsv    driver_cell load_cell pin                    (DSP/BRAM cascade links: must stay adjacent)
#        <outdir>/sites.tsv   site type rpm_x rpm_y clock_region slr pblock used_by_other
lassign $argv dcp out pat
if {$pat eq ""} { set pat "*seq_align_multiple_static*" }
file mkdir $out
open_checkpoint $dcp
set types {RAMB36E2 RAMB18E2 DSP48E2 URAM288}
set cells [get_cells -hier -quiet -filter "IS_PRIMITIVE && (REF_NAME == RAMB36E2 || REF_NAME == RAMB18E2 || REF_NAME == DSP48E2 || REF_NAME == URAM288) && NAME =~ $pat"]
set f [open $out/cells.tsv w]
foreach c $cells { puts $f "$c\t[get_property REF_NAME $c]\t[get_property LOC $c]" }
close $f
puts "HBP cells: [llength $cells]"
# cascades: dedicated cascade output pins that drive another hard block
set f [open $out/casc.tsv w]
foreach c $cells {
  foreach p [get_pins -quiet -of_objects $c -filter {DIRECTION == OUT && (NAME =~ */PCOUT* || NAME =~ */ACOUT* || NAME =~ */BCOUT* || NAME =~ */CARRYCASCOUT* || NAME =~ */MULTSIGNOUT* || NAME =~ */CASDOUT* || NAME =~ */CASDOMUX* || NAME =~ */CASOUT*)}] {
    set n [get_nets -quiet -of_objects $p]
    if {$n eq ""} { continue }
    foreach l [get_pins -quiet -of_objects $n -filter {DIRECTION == IN && IS_LEAF}] {
      set lc [get_cells -of_objects $l]
      if {[lsearch -exact $types [get_property REF_NAME $lc]] >= 0} { puts $f "$c\t$lc\t[get_property REF_PIN_NAME $p]" }
    }
  }
}
close $f
# sites with geometry, region and pblock membership
set pbs [get_pblocks -quiet pblock_dynamic_SLR*]
array set inpb {}
foreach pb $pbs { foreach s [get_sites -quiet -of_objects $pb] { set inpb($s) [get_property NAME $pb] } }
array set kern {}
foreach c $cells { set l [get_property LOC $c]; if {$l ne ""} { set kern($l) 1 } }
set f [open $out/sites.tsv w]
foreach t {RAMB36 RAMB18 DSP48E2 URAM288} {
  foreach s [get_sites -quiet -filter "SITE_TYPE == $t"] {
    set slr [get_slrs -quiet -of_objects $s]
    set used [expr {[get_property IS_USED $s] && ![info exists kern($s)] ? 1 : 0}]
    set pb [expr {[info exists inpb($s)] ? $inpb($s) : "-"}]
    puts $f "$s\t$t\t[get_property RPM_X $s]\t[get_property RPM_Y $s]\t[get_property CLOCK_REGION $s]\t$slr\t$pb\t$used"
  }
}
close $f
puts HBP_EXPORT_DONE
