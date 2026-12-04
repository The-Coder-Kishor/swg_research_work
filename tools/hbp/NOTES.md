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
- **Engine logic pblocks (2026-12-03, `tools/hbp_place.py --pblock SLACK`, default off = unchanged output).** On top of
  the BRAM/DSP LOCs, each engine's logic gets a child pblock `hbp_cu<k>_e<e>` (PARENT = `pblock_dynamic_SLR<s>`, so
  the kernel cells already in the SLR pblocks are accepted). Members: every non-RAMB/DSP/URAM primitive of
  `FillTask_<e>_U0`, `WalkTask_<e>_{0,1}_U0` and the FIFOs between them: `words/jobs/req_<e>_{0,1}_U`,
  `crd/done_{2e,2e+1}_U` (the HLS flat index; index 0 is `crd_U` / `done_U`; checked in the XO's KPN.v).
  Region: the BRAM leaf boxes are no use for logic. On the chip every cut is along x, so the leaves are full-height
  strips, and where two BRAM columns sit together (x 1240-1344) an engine gets a strip only a couple of SLICE columns
  wide. The Tcl instead re-cuts the **same bisection tree** (same axes, same engine order) by **SLICE count** of
  the parent pblock: a half-open partition, disjoint by construction, inside the die and out of the static shell
  (only the parent pblock's SLICEs are used, as per-column runs merged into rectangles). Inside its leaf, an engine's
  rectangle starts at the bounding box of its new BRAM/DSP sites and grows 2 % per side per step until it holds
  (1+SLACK) x need, where need = max(LUT/8, FF/16) SLICEs (LUTRAM weighted by its LUT count). Per-engine lines
  `HBP_PB ...` go to `<outdir>/pblocks.txt`, `pblock_util_preplace.rpt` is written when the file is sourced, and
  hbp_run.tcl writes `pblock_util.rpt` after routing. Each pblock command is caught (`HBP_PB_ERR`), not fatal.
  New `tcl/hbp_pbcheck.tcl` = quick check (open, record baseline, unplace, source, report; no place).
- **Bug found: 12 DSP sites are "loc is blocked"** for place_cell although they are unused, not PROHIBIT, not
  reserved: DSP48E2_X24 Y122/123/129/130/132/137/138/139/143/145/147/153 (SLR1, CR X5Y5-Y6; Vivado's own placement
  never uses X24 Y87-155 either; probably locked static routing). The old locs.tcl put CU2 engine 0 DSPs there, so
  **chip hbp 146043 FAILED at `source locs.tcl` after 15 min**. The v++ relink 146044 (FLOORPLAN=hbp, same locs.tcl)
  was NOT affected: its pre-hook sourced the file fine (floorplan_hbp.log: 19456 fixed cells), so the blocking only
  exists in a reopened routed checkpoint (static routing locked), not at link time. Fix: hbp_place.py skips the sites in
  `<export>/blocked.tsv` (now these 12), and the generated Tcl places each batch of 200 with place_cell; when a batch
  fails it places those cells one at a time, logs `HBP_PLACE_ERR` per cell, leaves misses to the placer and fixes the rest.
  Tolerant locs with no pblocks for a rerun of the hbp arm: out/hbp/swg_v4_qc_pe256_nb4_nk4_L256_impx_exp/locs_tol.tcl.
- **pblock validation on the chip export** (tcl/hbp_pbcheck.tcl, `--pblock 0.2`). Job 146060 hit the blocked DSPs
  (found 10 of them); 146064 found that a `-filter IS_PLACED` fix line returned nothing; 146069 failed in the pblock
  Tcl because `PRIMITIVE_GROUP == LUT` is empty (on US+ LUTs are group CLB; now counted by REF_NAME) and found 2 more
  blocked DSPs. **146077 passed:** `HBP_PLACE fixed 3072 cells, 0 left to the placer`, 16 pblocks created, PARENT
  pblock_dynamic_SLR0/1 accepted, cells added, no HBP_PB_ERR. (Its last step showed that
  `report_utilization -pblocks` takes one pblock in 2025.1; now looped with -append.) Per engine (out/hbp/
  swg_v4_qc_pe256_nb4_nk4_L256_impx_pbcheck/pblocks.txt): ~67k primitives (FillTask 59k, walkers 2x2.5k,
  words FIFOs 2x1.3k; jobs/req/crd/done 14-75 each), 30.1-31.2k LUT-equivalents, 35.1-35.4k FF,
  need = 3.77-3.90k SLICEs. The SLICE-balanced leaves hold 5.15-5.64k SLICEs each. The pblocks hold **4.56-5.31k
  SLICEs (cap/need 1.21-1.38; 1.38 = CU1 e0, whose hard-block bbox alone is already that big)**, full die height
  (240 rows), 3-14 sub-ranges each (columns are split around the parent's holes). Baseline: in the source routed DCP
  (SSI_SpreadLogic_high) the same engines (Fill+walkers+words) cover **5.3-8.9k SLICEs in 9-18 clock regions**
  (baseline.txt). So the fence is ~0.6-0.9x the area Vivado spreads them over: a real squeeze; watch for congestion.
- **Chip A/B, B arm submitted:** `hbp_chip_pb` **146078** (tcl/hbp_run.tcl, routed impx DCP ->
  out/hbp/swg_v4_qc_pe256_nb4_nk4_L256_impx_run_hbppb, locs_pb.tcl). Earlier submissions 146065 / 146070 were
  cancelled while pending (locs bugs above). The A arm is the control 146042. The no-pblock hbp arm (146043) needs a
  rerun with locs_tol.tcl if wanted.
- 146043 rerun as **146082** with locs_tol.tcl (blocked sites skipped) -> out/hbp/swg_v4_qc_pe256_nb4_nk4_L256_impx_run_hbp2. 145950 (impx source) closed at 271.1 MHz.
- 146078 FAILED (DRC HDPR-18: phys_opt-inserted BUFGCE cells ap_enable_reg_pp0_iter2_BUFG_inst were added to engine pblocks, which have no BUFG range). Fixed: REF_NAME !~ BUFG* excluded in hbp_place.py and locs_pb.tcl; rerun **146099**.
- 2026-12-04 chip A/B control 146042 DONE: kernel clock WNS −0.053 ns at 3.333 ns → 295.3 MHz (367 min,
  out/hbp/swg_v4_qc_pe256_nb4_nk4_L256_impx_run_ctrl). This bench re-places and re-routes the kernel inside the
  routed impx DCP with the impx settings; its number is higher than the v++ result (271.1) and is only the
  baseline for the hbp (146082) and hbp+pblock (146099) arms.
  Caveat found on inspection: the bench run is not a deployable implementation. Overall WNS −0.270 / WHS −0.320
  (2,015 hold failures) sit in shell clocks (dma_ip_axi_aclk, pipe_clk, GTY TXOUTCLK, PCIe user clock), which v++
  closes. So the bench's 295.3 MHz is optimistic against v++ (271.1 MHz for the same netlist and settings), and it
  only ranks the arms against each other. A winning arm still has to go through the v++ relink (146044) and the card.
- 2026-12-04 chip A/B hbp + per-engine logic pblocks 146099 DONE (314 min): kernel WNS **−1.438** (209.6 bench MHz
  vs control 295.3). Worst path: WalkTask_0_1 ap_CS_fsm_reg → itself, 1 LUT, 4.6 ns of route (97.6 %). The pblocks
  (1.21-1.38× capacity) are too tight: the router detours around full regions and the walker FSM, which talks to
  shared CU logic outside the pblock, gets stretched. Pblock arm DROPPED; the no-pblock hbp arm (146082) remains.
- 2026-12-04 **v++ relink with hard-block placement 146044 DONE: kernel 292.7 MHz** (v4_qc 262.6, impx 271.1 for
  the same XO). The 19,456 fixed RAMB/DSP locations keep each engine within 4-8 clock regions, and Vivado placed the
  rest around them. This is a real v++ implementation (shell timing closed), unlike the bench. hbm_aclk at +0.022
  (450 MHz kept, as in the impx build that tripped the firewall), so the card run decides. If exact and clean:
  ~1,165 GCUPS for v4_qc, and the same flow should be applied to v4_qx.
- 2026-12-04 card, hbp relink (pipe_swg_v4_qc_pe256_nb4_nk4_L256_hbp.log): correct_mix / adv / edge / affedge
  **all EXACT** (mix 715.0 GCUPS vs v4_qx 688.5, i.e. the clock gain is real). tput (200,000 pairs) failed: first
  kernel pass took 0.5095 s (normal 0.0121 s), then "unable to sync BO: Input/output error"; firewall afterwards
  Level 5 DATA_H2C ERRS_RID|ERRS_BRESP (same signature as the v4_qc impx build). Try 2 (logs/card_swg_v4_qc_hbp_try2.log)
  failed at once: card left in a bad state by try 1. Reloading another xclbin failed ("Invalid argument"; then
  "failed to load xclbin: Resource deadlock avoided"), xbutil examine showed no xclbin, MIG not calibrated.
  Recovered with `xbutil reset -d 0000:02:00.1 --force` (hot reset, OK).
- hbm_aclk is NOT the discriminator: v4_qx (clean, 1,082.8) also runs hbm_aclk at 450 MHz. Common to both failing
  builds: the impx link settings (AggressiveExplore phys_opt/route + post-route phys_opt) — but v4_qr impx was clean.
- Test after reset (scratchpad hbmtest2.sh, logs/card_after_reset_<build>.log): (1) v4_qx rerun = card health check,
  (2) hbp xclbin with hbm_aclk patched 450 → 400 MHz in CLOCK_FREQ_TOPOLOGY (xclbinutil --replace-section;
  dist/swg_v4_qc_pe256_nb4_nk4_L256_hbp_hbm400.tar.gz; lowering a clock is timing-safe), (3) hbp unchanged, try 3.
- **Root cause found (node08 dmesg, xclmgmt 0000:02:00.0):** repeated "clock_wiz_status_check: **Critical temperature
  or power event, kernel clocks have been stopped**" + "health_check_cb: Card requires pci hot reset". The card's
  own protection stopped the kernel clocks during the long tput run: that is the 0.5 s pass, the failed BO sync and
  the DATA_H2C firewall trip. So the failures of the impx and hbp builds are power/thermal limit hits under sustained
  load (U50: 75 W max, passive cooling), not a logic or timing fault; the faster builds draw more.
- After the user-PF hot reset all three post-reset runs (v4_qx health check, hbp_hbm400, hbp) failed at xclbin load
  ("failed to load xclbin: Connection timed out"); xbutil shows no sensors and 0 W (management controller down).
  The card needs a management-PF reset (root: `xbmgmt reset -d 0000:02:00.0`) or a node08 power cycle. All card runs
  are blocked until then; the failed attempts are kept as results/card/<build>/card_after_reset_loadfail.log.
- Next once the card is back: log power/temperature (xbutil examine -r electrical thermal) every few seconds during
  tput to measure the margin, and if needed cap power (fewer back-to-back runs, or a lower kernel clock via the
  xclbin clock section, which is timing-safe) to pick the fastest build that stays inside the limit.
- Chip bench hbp arm 146082 (locs_tol.tcl) DONE: kernel WNS −0.195 (283.4 MHz) vs control −0.053 (295.3). The bench
  ranks hbp worse, the opposite of the v++ result (292.7 with hbp vs 271.1 without, same XO and settings). Bench
  closed: it re-implements without the shell constraints and does not predict v++.
