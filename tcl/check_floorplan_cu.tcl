# Dry run of floorplan_cu.tcl on the routed v4_qr chip (145360): opens the DCP, applies the CU pblocks to the placed
# design and reports their capacity and the cells outside them. Usage: TCL=tcl/check_floorplan_cu.tcl
#   TCL_ARGS="<routed.dcp> <out_dir>" sbatch slurm/vivado_tcl.sh
lassign $argv dcp out
file mkdir $out; set ::env(PRESCALE_OUT) $out
open_checkpoint $dcp
foreach p {pblock_dynamic_region pblock_dynamic_SLR0 pblock_dynamic_SLR1} {
  puts "PB $p: [get_property GRID_RANGES [get_pblocks $p]]"
}
puts "SLR0 CRs: [get_clock_regions -of_objects [get_slrs SLR0]]"
source [file dirname [info script]]/floorplan_cu.tcl
puts [exec cat $out/floorplan_cu.log]
foreach pb [get_pblocks pb_cu*] { puts "$pb: [get_property GRID_RANGES $pb]" }
report_drc -checks {PBLK-1 PBLK-2 HDPR-30 HDPR-41} -file $out/drc_pblk.rpt
puts [exec head -c 3000 $out/drc_pblk.rpt]
puts "CHECK_FLOORPLAN_DONE"
