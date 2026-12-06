# Timing probe for tcl/layout_analysis.tcl's per-cell loop (why is it so slow?).
#   TCL=$PWD/tcl/layout_probe.tcl TCL_ARGS="<routed.dcp> <out.txt>" sbatch slurm/vivado_tcl.sh
lassign $argv dcp outf
set F [open $outf w]
proc tm {name body} { global F; set t [clock milliseconds]; uplevel 1 $body; puts $F "[format %-28s $name] [expr {[clock milliseconds] - $t}] ms"; flush $F }
open_checkpoint $dcp
tm get_cells { set cells [get_cells -hier -filter {IS_PRIMITIVE && STATUS != UNPLACED && PRIMITIVE_LEVEL != INTERNAL}] }
puts $F "cells [llength $cells]"
tm props { set nm [get_property NAME $cells]; set rf [get_property REF_NAME $cells]; set loc [get_property LOC $cells] }
tm plain_copies { set nm2 [lrange $nm 0 end]; set loc2 [lrange $loc 0 end] }
set N 20000
tm sub_vivado { set a [lrange $nm 0 $N-1] }
tm foreach_vivado_list_20k { set i 0; foreach n $nm { if {[incr i] > $N} break } }
tm foreach_plain_list_20k { set i 0; foreach n $nm2 { if {[incr i] > $N} break } }
tm lindex_vivado_2k { for {set i 0} {$i < 2000} {incr i} { set x [lindex $nm $i] } }
tm lindex_plain_2k { for {set i 0} {$i < 2000} {incr i} { set x [lindex $nm2 $i] } }
tm dirname_20k { foreach n [lrange $nm2 0 $N-1] { set p [file dirname $n] } }
set d [dict create]; foreach l [lrange $loc2 0 $N-1] { dict set d $l 1 }
tm dict_exists_20k { foreach l [lrange $loc2 0 $N-1] { dict exists $d $l } }
tm regexp_20k { foreach n [lrange $nm2 0 $N-1] { regexp {seq_align_multiple_static_(\d+)/inst/(.*)$} $n -> a b } }
close $F
