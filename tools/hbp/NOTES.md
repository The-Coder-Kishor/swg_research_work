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
- **OOC A/B result (2026-12-03):** control 145957 WNS -0.039 @ 2.6 ns = **378.9 MHz**; hbp 145958 WNS -0.261 = **349.5 MHz
  (-7.8 %)**. Both worst paths: store BRAM read (CLKBWRCLK) -> 16-array bank mux (LUT6 + MUXF7) -> words FIFO
  LUTRAM write; route 1.50 ns (ctrl) vs 1.70 ns (hbp). All 64 store BRAMs of an engine funnel into one FIFO, and the
  squarer compact region put the funnel farther from part of the BRAMs than Vivado's own strip-shaped placement.
  => In OOC (one CU on an empty die) the compaction does not help; Vivado's placement is already compact there.
  The chip case differs (16 engines competing for 99 % of BRAM), so the chip A/B in the chain still runs, but expect
  little. Side result: the control flow itself (AggressiveExplore phys_opt + route + post-route phys_opt) gave 378.9
  MHz vs 360 MHz from the standard OOC flow on the same netlist (+5 %): supports threads A7 / B.
  Ideas if continuing: place only the BRAMs and leave DSPs free; shape each engine region as a narrow strip along the
  BRAM columns with the FIFO end in the middle; v4_nw (1-bank packets) removes the bk[g-1] half of this mux.
- 2026-12-03 chip chain: export 146031 OK (chain stopped: looked for logs/swg_vtcl-<id>.out, but -J hbp_exp names it hbp_exp-<id>.out; fixed, export reused). Placer: per-engine spans 5-12 → 4-8 clock regions. Chip A/B 146042 ctrl / 146043 hbp. Relink 146044 uses the source's reused XO (from build_params.txt) and the same impx VPP_LINK_EXTRA, so hbp is the only difference.
