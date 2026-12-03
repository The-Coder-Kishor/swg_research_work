# Hard-block placement (hbp): RapidLayout-style BRAM / DSP placement for the fill engines
Started 2026-12-03 (user: add RapidLayout and DREAMPlaceFPGA to the flow to raise the chip clock).
Flow: tcl/hbp_export.tcl -> tools/hbp_place.py -> tcl/hbp_run.tcl (test bench, control vs hbp) and
tcl/floorplan_hbp.tcl (v++ PLACE_DESIGN pre-hook, build.sh FLOORPLAN=hbp HBP_LOCS=...); full chain run/hbp_chain.sh.
Method: per die, free RAMB36 sites are split among the engines by recursive balanced bisection (engines ordered by
their Vivado centroid at each cut), DSPs follow the same cuts, and an optimal assignment keeps Vivado's relative
arrangement inside each engine (compaction, not a new topology). No cascades in the kernel (export: 0 links).

## Log
- Export on the v4_qc OOC CU (out/ooc/swg_v4_qc_nb4_v2.6/routed.dcp): job 145956 -> out/hbp/ooc_qc (512 DSP,
  272 RAMB36, 2 RAMB18; 0 cascades). Placer: engines 0-3 old span 1712x185 / 1240x291 / 1640x258 / 1712x257 in
  7 / 9 / 9 / 11 clock regions -> 520x434 / 688x359 / 616x484 / 640x464 in 8 / 5 / 5 / 6.
- OOC A/B on that CU (tcl/hbp_run.tcl, same directives): control **145957** -> out/hbp/ooc_qc_run_ctrl,
  hbp **145958** -> out/hbp/ooc_qc_run_hbp. Running.
- Chip chain (run/hbp_chain.sh swg_v4_qc_pe256_nb4_nk4_L256_impx v4_qc swg_v4_qc_pe256_nb4_nk4_L256_hbp):
  waiting for the routed.dcp of relink 145950; then export, chip test bench (ctrl / hbp) and relink with FLOORPLAN=hbp
  -> card. Log logs/hbp_chain_swg_v4_qc_hbp.log.
