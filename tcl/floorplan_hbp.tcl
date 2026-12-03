# floorplan_hbp.tcl: v++ PLACE_DESIGN pre-hook (slurm/build.sh FLOORPLAN=hbp) that fixes the fill engines' BRAM and
# DSP sites from a placement file made by tools/hbp_place.py (RapidLayout-style hard-block placement).
# Env: HBP_LOCS=<absolute path to locs.tcl>. Log in $PRESCALE_OUT/floorplan_hbp.log.
set o [expr {[info exists ::env(PRESCALE_OUT)] ? $::env(PRESCALE_OUT) : "."}]
file mkdir $o
set log [open $o/floorplan_hbp.log w]
if {![info exists ::env(HBP_LOCS)] || ![file exists $::env(HBP_LOCS)]} {
  puts $log "HBP_LOCS not set or missing: no hard-block placement applied"; close $log; return
}
puts $log "sourcing $::env(HBP_LOCS)"
if {[catch { source $::env(HBP_LOCS) } err]} { puts $log "ERROR applying locs: $err"; close $log; error $err }
puts $log "fixed cells: [llength [get_cells -hier -quiet -filter {IS_LOC_FIXED && NAME =~ *FillTask_*}]]"
close $log
