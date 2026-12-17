open_checkpoint /home/cs2401.02/uram/sw13/out/a140_f333_b/diag/routed.dcp
proc slc {cells} { if {[llength $cells]==0} {return 0}; return [llength [get_sites -quiet -of $cells -filter {SITE_TYPE =~ SLICE*}]] }
proc row {name pat} {
  set c [get_cells -quiet -hier -filter "IS_PRIMITIVE==1 && NAME =~ $pat"]
  set lut [llength [filter -quiet $c {PRIMITIVE_GROUP==LUT}]]
  set ff  [llength [filter -quiet $c {PRIMITIVE_TYPE =~ REGISTER.*}]]
  set lm  [llength [filter -quiet $c {PRIMITIVE_GROUP==DISTRIBUTED_MEMORY || PRIMITIVE_GROUP==SHIFT}]]
  set br  [llength [filter -quiet $c {PRIMITIVE_GROUP==BLOCKRAM && REF_NAME !~ URAM*}]]
  set ur  [llength [filter -quiet $c {REF_NAME =~ URAM*}]]
  puts "HROW $name cells [llength $c] lut $lut ff $ff lutmem $lm bram $br uram $ur slices [slc $c]"
}
set all [get_cells -hier -filter {IS_PRIMITIVE==1}]
puts "HROW chip_slices [slc $all]"
set K level0_i/ulp/sw_kernel_1/inst
row kernel_all "$K/*"
row core_all "$K/core/core/*"
foreach u {0 1 50 100 127 132 139} {
  row unit$u "$K/core/core/units\[$u\].u/*"
  row unit${u}_chain "$K/core/core/units\[$u\].u/arr/chain/*"
}
row mm2s "level0_i/ulp/mm2s_1/*"
row s2mm "level0_i/ulp/s2mm_1/*"
report_utilization -hierarchical -hierarchical_depth 4 -file hier_util.rpt
report_utilization -cells [get_cells level0_i/ulp/sw_kernel_1/inst/core/core/units\[0\].u] -hierarchical -hierarchical_depth 6 -file unit0_hier.rpt
puts HIERDONE
