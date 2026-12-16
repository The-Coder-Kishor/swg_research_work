# Run registry (by experiment thread)

Detailed change / mechanism for each thread: designs/RUNS_EXPLAINED.md.
Every slurm job or pipeline appears once here and also in its experiment's own notes (**notes** line of each thread).
Within a thread, stages are listed in order; `→` means "next stage of", `⟲` means "rerun of" (same inputs).
Status: RUNNING / WAITING / DONE (result) / LOST (quota, 2026-12-03) / FAILED / CANCELLED.

## How a change turns into GCUPS
Kernel GCUPS = engines × 256 PEs × chip clock × fill efficiency (0.972) / 1000, on full 256×256 pairs.
So a run can improve the value only through one of three levers:
- **Clock (C):** a shorter worst path raises the chip clock that Vivado's auto-scaling settles on. GCUPS scales 1:1
  with it. OOC Fmax predicts it: chip ≈ 0.64 × OOC for v4_qr, 0.73 for v4_qc.
- **Engines (E):** fewer LUTs, BRAMs or DSPs per engine let more engines fit. GCUPS scales 1:1 with engine count.
  Today BRAM caps us at 16 engines, so LUT savings pay off only once the pointer store also shrinks.
- **Efficiency (F):** fewer stall cycles. Measured by the csim cycle model (`slot_probe`, "rounds"; lower is better).

**Current best:** v4_qx on the U50 at 273.3 MHz, **1,082.8 GCUPS, EXACT** (thread J; was v4_qc 1,043.8, thread A).
That's +10.5 % over the v4_qr baseline, 944.6 GCUPS at 237.3 MHz (thread 0).

---

## Thread 0: v4_qr baseline (reference for everything below)
Change: the existing design, 16 engines × 256 PEs; it went to the chip build without modification.
- 145360 chip build → card run node08 → **237.3 MHz, 944.6 GCUPS, EXACT**. OOC 144150: 372 MHz, 26.53k LUT/engine
  (⟲ 145620 at VCLK 2.7: 362 MHz, so the run-to-run noise is about 3 %).
- notes: designs/swg_v4_qr/NOTES.md

## Thread A: credit-based words FIFO (PLAN C2) → v4_qc. Lever C. **KEPT, new best**
- **Change:** the fill tracks credits for the walker FIFO (8 at power-on; the walker returns one credit per packet
  consumed) instead of reading the FIFO's `full_n`.
- **Mechanism:** on the v4_qr chip, the worst path (−0.881 ns at 300 MHz) ran from `full_n` over a long route into the
  fill's column counter. Credits are local registers, so that path disappears. Cost: +0.7k LUT/engine.

| stage | job | what it adds | result |
|---|---|---|---|
| 1 | 145680 | csim, bit-exact vs swg_ref.py, mutants | PASS (46 runs) |
| 2 → 1 | 145681 | cosim (RTL) | PASS |
| 3 → 2 | 145682 | OOC CU timing / LUT | 360 MHz, 27.26k LUT/engine. Within noise of v4_qr (OOC can't see the chip-only route) |
| 3b ⟲ 3 | 145764 LOST ⟲ **145935** | second OOC sample at VCLK 2.7 (noise) | 364 MHz (WNS −0.046), 27.23k LUT/engine. Two samples 360 / 364: v4_qc ≈ v4_qr in OOC, as expected |
| 4 → 3 | 145705 | chip build | link done: **262.6 MHz** (+10.7 %); wrapper died on the quota |
| 5 → 4 | 145934 | salvage: copy and bundle the finished link (run/salvage_link.sh) | DONE |
| 6 → 5 | card run (2nd try; 1st was killed with my shell after the kernel reps) | U50 throughput + exactness | **1,043.8 GCUPS EXACT** |
| 7 → 4 | **145950** | relink of the same XO, AggressiveExplore phys_opt / route / post-route phys_opt (thread B settings on v4_qc) | chip **271.1 MHz** (+3.2 %); card: exact, kernel ~1,078 GCUPS (est.), but the **AXI firewall trips** (DATA_H2C BRESP) at the end-to-end step 3/3 runs: build NOT usable |
| 8 → 7 | 146044 | hard-block placement relink (thread H) | chip **292.7 MHz** (+11.5 % vs v4_qc 262.6, +7.1 % vs v4_qx 273.3); hbm_aclk +0.022 (kept at 450, as in the impx build that tripped the firewall); card: 4 correctness sets EXACT; tput crashes (firewall DATA_H2C trip, card needed hot reset); cause: card's critical temperature/power protection stopped the kernel clocks; card now needs a root mgmt reset; BLOCKED (tools/hbp/NOTES.md) |
- notes: designs/swg_v4_qc/NOTES.md

## Thread B: implementation settings only, same v4_qr XO (no design change). Lever C
- **Mechanism:** more Vivado effort (AggressiveExplore physical optimisation and routing, plus a post-route physical
  optimisation pass) or a pessimistic placement mode (ExtraNetDelay_high: assumes long wires are slower, so it keeps
  logic tighter). A shorter worst path means a higher auto-scaled clock. No risk to exactness (same netlist).

| stage | job | settings | result |
|---|---|---|---|
| B1 → thread 0 XO | 145761 LOST ⟲ **145942** | impx: AggressiveExplore ×3 | chip **243.1 MHz** (+2.4 % on 237.3); card **964.6 GCUPS EXACT** (+2.1 % on 944.6). KEPT as setting |
| B2 → thread 0 XO | 145762 CANCELLED (mis-submission: preset overrode the place directive; fixed with PLACE_OVERRIDE) ⟲ 145763 | pend: place ExtraNetDelay_high | routed WNS −0.806 ns @ 300 → ~242 MHz (+2 %); hung after quota, CANCELLED, not repeated |
- Applied to v4_qc as A7 (145950). B1 tells whether the settings help on their own.
- notes: designs/swg_v4_qr/NOTES.md ("relinks")

## Thread C: tighter HLS scheduling clock (v4_qr, OOC only). Lever C
- **Mechanism:** HLS pipelines more deeply when told the clock is 350 / 400 MHz instead of 300. That gives shorter
  logic per stage (higher Fmax), at some cost in FFs and LUTs. If OOC Fmax rises ≥ 5 % for acceptable LUTs, it's
  worth a chip build.

| job | HLS clock | output | result |
|---|---|---|---|
| 145765 LOST ⟲ **145936** | 350 MHz (HLS_PERIOD 2.857) | out/ooc/swg_v4_qr_nb4_v2.6_h350 | 366 MHz, 26.97k LUT/engine. No gain (v4_qr 362-372). CLOSED |
| 145766 LOST ⟲ **145937** | 400 MHz (HLS_PERIOD 2.5) | out/ooc/swg_v4_qr_nb4_v2.6_h400 | 368 MHz, 27.23k LUT/engine. No gain; worst path is the loop-carried `st_alive` recurrence, which HLS can't split. CLOSED |
- notes: designs/swg_v4_qr/NOTES.md

## Thread D: narrower walker windows (PLAN A3) → v4_nw. Lever E (+ C)
- **Change:** a window packet carries 1 bank (32 rows, 128 b) instead of 2 banks (64 rows, 256 b). A walker step only
  ever moves up or left, so rows below the current one are never needed.
- **Mechanism:** each words FIFO (~650 LUT read mux) and the walker's window registers and shifter halve in width.
  Expected −0.6 to −1k LUT/engine, and a smaller walker that is easier to time. Costs at most one extra re-request
  per walk.

| stage | job | what | result |
|---|---|---|---|
| 1 | 145770 / 145771 | cycle model, WR 32 / 16 rows | +0.02-0.04 % / +0.24-0.43 % rounds. WR32 chosen (WR16 +20 % if walkers slow down) |
| 2 → 1 | 145772 | csim | PASS |
| 3 → 2 | 145775 (dup 145781) | cosim | PASS |
| 4 → 3 | 145776 LOST ⟲ **145938** | OOC: measures the LUT saving and clock | **383 MHz** (WNS −0.012, 2 failing), **23.72k LUT/engine (−2.8k, −10.6 %)**; walker 1.58k → 0.82k LUT. WIN → port to v4_qc |
- notes: designs/swg_v4_nw/NOTES.md

## Thread E: fill `in_tok` fan-out split → v4_it. Lever C
- **Change:** the query-ring load enable comes from 8 distinct per-32-PE-group registers `qe[g]` instead of one
  `in_tok` register. The load moved one cycle later, with cycle-for-cycle identical behaviour.
- **Mechanism:** in_tok drove ~756 loads per engine, with the most routed wire of any net on the chip (~4,000-4,500
  PIPs). Splitting it gives ~96 loads each, placed near their group, so a shorter net delay.

| stage | job | result |
|---|---|---|
| 1 | 145773 csim | PASS |
| 2 → 1 | 145774 cosim | PASS (II = 1) |
| 3 → 2 | 145782 LOST ⟲ **145939** OOC | 360 MHz (WNS −0.178), 26.80k LUT/engine. No gain (below v4_qr 362-372): the extra pipeline-enable replicas became the worst path. CLOSED |
- notes: designs/swg_v4_it/NOTES.md

## Thread F: walker `w_phase` fan-out (PLAN C3) → v4_wp. Lever C
- **Change:** the window / accumulator updates moved out of the phase branch, so phase drives a few flags instead of
  gating ~1,000 register enables.
- **Mechanism:** a fan-out of 1,007 per walker was the largest kernel net on the chip, so cutting it shortens that
  path. Risk: the HLS estimate for the walker loop got worse (6.24 vs 5.09 ns). OOC decides.

| stage | job | result |
|---|---|---|
| 0 | 145768 / 145769 | first attempt: PASS, but HLS chained stream ops (7.04 ns). Rejected, reverted |
| 1 → 0 | 145778 csim | PASS |
| 2 → 1 | 145779 cosim | PASS (II = 1) |
| 3 → 2 | 145787 LOST ⟲ **145940** OOC | 378 MHz (WNS −0.049), 26.64k LUT/engine. Small gain (+1.6 % on 372, inside noise); walker no longer the worst path. Port with D |
- notes: designs/swg_v4_wp/NOTES.md

## Thread G: store-phase `st_pws` per-bank split → v4_pw. Lever C
- **Change:** `st.pws[g] = s2 | !rp2[top_g]`, which is harmless because it's read only when that bank writes. This
  makes the 8 per-bank copies distinct functions, so HLS and Vivado can't merge them back into one register.
- **Mechanism:** the single merged register selected the write set of all 64 store BRAMs. The worst OOC paths of
  v4_qr and v4_qc start there. 8 local copies give shorter nets to each bank.

| stage | job | result |
|---|---|---|
| 1 | 145784 csim | PASS |
| 2 → 1 | 145785 cosim | PASS (II = 1); RTL shows 8 distinct registers |
| 3 → 2 | 145793 LOST ⟲ **145941** OOC | 376 MHz (WNS −0.062, 17 failing), 26.54k LUT/engine. Small gain (inside noise); `pws` no longer the worst start point. Port with D |
- notes: designs/swg_v4_pw/NOTES.md

**Threads D-G next stage:** each one that helps in OOC is ported onto v4_qc. Those that help are combined into one
design, then go to the chip build and card.

## Thread J: port the OOC winners onto v4_qc → v4_qn, v4_qx. Lever C (+ E)
- **Change:** v4_qn = v4_qc + D (1-bank windows). v4_qx = v4_qc + D + F (walker phase) + G (per-bank pws).
  E (in_tok split) and C (HLS clock targets) gave nothing in OOC and are left out.
- **Mechanism:** the credit FIFO fixed the chip's worst path. These changes shorten the next ones: D makes the
  walker and FIFO half as wide (−2.8k LUT/engine), F removes the 1,007-load w_phase net, G gives each store bank its
  own write-set register. v4_qn vs v4_qx shows whether F + G add anything on the chip.

| stage | v4_qn job | v4_qx job | what | result |
|---|---|---|---|---|
| 1 | 146019 | 146022 | csim, bit-exact vs swg_ref.py, mutants | PASS / PASS (46 runs each) |
| 2 | 146020 | 146023 | cosim (RTL) | PASS / PASS |
| 3 | 146021 | 146024 | OOC CU timing / LUT | qn **379 MHz**, 23.76k LUT/eng; qx 359 MHz, 23.91k (wp + pw add nothing in OOC) |
| 4 → 1, 2 | 146025 | 146026 | chip build (afterok csim + cosim; SAVE_DCP=1) | qn **251.6 MHz** (below qc 262.6); qx **273.3 MHz** |
| 5 → 4 | pipe_swg_v4_qn.log | pipe_swg_v4_qx.log | RapidWright + U50 card run | qn 1,004.0 GCUPS EXACT (−3.8 %, dropped); **qx 1,082.8 GCUPS EXACT, new best (+3.7 %)**, all 5 sets exact, no firewall trip |
| 6 → 4 | | **146109** | v4_qx relink (same XO): AltSpreadLogic_high + impx (AggressiveExplore phys_opt / route + post-route phys_opt), swg_v4_qx_pe256_nb4_nk4_L256_alts → card | chip **279.8 MHz** (+2.4 % vs qx 273.3); card BLOCKED (U50 down after the power/thermal event) |
| 7 → 4 | | **146110** | v4_qx relink: impx only (placer SSI_SpreadLogic_high), swg_v4_qx_pe256_nb4_nk4_L256_impx → card; firewall check | chip **274.2 MHz** (+0.3 %); card BLOCKED |
| 8 → 4 | | export **146118** → place → relink | v4_qx hard-block placement + impx settings (run/hbp_chain.sh, HBP_BENCH=0), swg_v4_qx_pe256_nb4_nk4_L256_hbp → card; log logs/hbp_chain_swg_v4_qx_pe256_nb4_nk4_L256_hbp.log || relink **146119**: kernel **300.0 MHz** (WNS −0.010 at 3.333 ns, within v++ tolerance, no auto-scaling; hbm_aclk +0.037); est. ~1,194 GCUPS. Job ended FAILED only because build.sh's freq grep finds nothing when timing is met (fixed; bundled by hand). Card: pending vadd board check + power logging |
- notes: designs/swg_v4_qn/NOTES.md, designs/swg_v4_qx/NOTES.md

## Thread K: pointer store out of BRAM (URAM) → v4_ur, v4_un, v4_uh. Lever C + E
- **Change:** the traceback pointer store moves from 64 RAMB36 per engine to URAM: all of it (v4_ur, v4_un) or half
  (v4_uh: banks 0-3 URAM, 4-7 BRAM).
- **Mechanism:** BRAM at 99 % scatters every engine over 7-13 clock regions (chip clock 0.64-0.73 of OOC). Freeing it
  lets engines be placed compactly (clock), and BRAM no longer caps the engine count at 16 (engines). Cost seen in
  OOC: URAM clock-to-out and URAM columns cost 6-9 % OOC clock. Only the chip shows the net effect.
- Why not tiling (URAM backing + BRAM cache): every pointer is written once at 1,024 b/cycle/engine and read at most
  once, so a cache has no reuse and URAM must absorb the full write rate anyway.

| stage | job | what | result |
|---|---|---|---|
| 1 | 145574-145621 | v4_ur it.1-4 csim / cosim / OOC (designs/swg_v4_ur/NOTES.md) | exact; OOC 326-354 MHz; parked |
| 2 → 1 | 146036 cancelled ⟲ **146039** | v4_ur it.4 chip build (16 engines) → card | FAILED (10.8 h): not legally routed, 645 node overlaps (route congestion). Not rerun: v4_un (same store + nw) already lost at 247.8 MHz |
| 3 → 1 | 146033 / 146034 / 146035 | v4_un = v4_ur + v4_nw: csim / cosim / OOC | csim PASS, cosim PASS; OOC **362 MHz**, 25.24k LUT/engine (v4_qn 379) |
| 4 → 3 | 146037 cancelled ⟲ **146040** | v4_un chip build, 16 engines → card | chip **247.8 MHz** (v4_qn 251.6, v4_qx 273.3): freeing BRAM does not raise the 16-engine clock; card **984.4 GCUPS EXACT** (all 5 sets exact, no firewall trip) |
| 5 → 3 | 146038 cancelled ⟲ 146041 FAILED ⟲ **146100** | v4_un18, 18 engines → card. NB6 × NK3 fails to compile (FAST_TBOUT=3 needs NB a power of two), so NB2 × NK9. 146100 FAILED at link: 9 CUs need more than the 33 HBM switch ports (`/hmss_0`) | FAILED, config dead |
| 5b → 3 | **146101** | v4_un20, 20 engines (NB4 × NK5) → card | CANCELLED by user at 19:10 (stuck 11 h in placement "Phase 3.4 Place Remaining", would have hit 24 h limit; no xclbin) |
| 6 → 3 | 146056 / 146057 / 146058 | v4_uh half-URAM store (SWG_UH_NURAM = SNBK/2): csim / cosim / OOC | DONE: CSIM_PASS (46), COSIM_PASS; OOC 360 MHz, 25.32k LUT/engine, 28 RAMB36 + 4 RAMB18 + 8 URAM/engine |
- notes: designs/swg_v4_ur/NOTES.md, designs/swg_v4_un/NOTES.md, designs/swg_v4_uh/NOTES.md

## Thread L: placer directive sweep on the v4_qc OOC CU (tcl/hbp_run.tcl, aggressive phys_opt / route). Lever C
- **Change:** only `place_design -directive`; control = SSI_SpreadLogic_high, 378.9 MHz (145957).
- **Mechanism:** different placer cost functions (net delay weighting, spreading, block-first placement). A winner
  goes to a chip relink of v4_qc.

| job | directive | output | result |
|---|---|---|---|
| 146045-146049 | (cancelled by mistake, resubmitted unchanged) | | |
| 146050 | ExtraNetDelay_high | out/pdir/qc_ExtraNetDelay_high | 385.8 MHz (WNS +0.008) |
| 146051 | AltSpreadLogic_high | out/pdir/qc_AltSpreadLogic_high | **386.8 MHz** (WNS +0.015), best |
| 146052 | Explore | out/pdir/qc_Explore | 379.7 MHz |
| 146053 | ExtraTimingOpt | out/pdir/qc_ExtraTimingOpt | 386.5 MHz (WNS +0.013) |
| 146054 | EarlyBlockPlacement | out/pdir/qc_EarlyBlockPlacement | 383.3 MHz |
| → chip | **146102** | v4_qc relink: AltSpreadLogic_high + impx settings (swg_v4_qc_pe256_nb4_nk4_L256_alts) → card | chip 265.3 MHz (below impx 271.1; the OOC directive gain did not carry over); card load failed (board down) |

## Thread H: hard-block placement, RapidLayout method (tools/hbp). Lever C
- **Change:** fix each fill engine's 64 BRAMs + 128 DSPs into a compact region of its die (recursive bisection; inside
  each engine, Vivado's relative arrangement is kept via optimal assignment). Vivado places everything else.
- **Mechanism:** RapidWright found single engines spread over up to 13 clock regions. That's the long wires that make
  the chip clock only 0.64-0.73 of OOC. Compact engines mean shorter nets and a higher clock. Logic is unchanged, so
  results stay exact.

| stage | job | what | result |
|---|---|---|---|
| 1 | 145956 | export hard blocks + sites (v4_qc OOC CU) | 0 cascades. Span 7-11 → 5-8 clock regions per engine |
| 2a → 1 | **145957** | OOC A/B: control (Vivado only, aggressive settings) | DONE: 378.9 MHz (standard OOC flow gave 360) |
| 2b → 1 | **145958** | OOC A/B: with hard-block placement | DONE: **349.5 MHz (−7.8 %)**: worst path store BRAM → bank mux → FIFO got longer |
| 3 → A7 (145950 routed.dcp) | 146031 + placer | chip export + placer for both dies | DONE: engines 5-12 → 4-8 clock regions (chain first stopped on a wrong log name; fixed, export reused) |
| 4 → 3 | **146042** ctrl / **146043** hbp | chip test bench control vs hbp | ctrl DONE: kernel WNS −0.053 @ 3.333 ns (295.3 MHz, bench number, only comparable to the hbp arms; 367 min); hbp ⟲ **146082** (locs_tol.tcl) PENDING; 146043 **FAILED** at `source locs.tcl`: DSP48E2_X24Y129 "loc is blocked" in the reopened routed DCP (12 such sites, see row 6) |
| 5 → 3 | **146044** | relink v4_qc XO (from build_params) with FLOORPLAN=hbp + the same impx settings → card | chip **292.7 MHz** (+11.5 % vs v4_qc 262.6, +7.1 % vs v4_qx 273.3); hbm_aclk +0.022 (kept at 450, as in the impx build that tripped the firewall); card: 4 correctness sets EXACT; tput crashes (firewall DATA_H2C trip, card needed hot reset); cause: card's critical temperature/power protection stopped the kernel clocks; card now needs a root mgmt reset; BLOCKED (tools/hbp/NOTES.md) |
| 6a → 3 | 146060, 146063, 146064, 146069 | pblock check (tcl/hbp_pbcheck.tcl) of locs_pb.tcl from `hbp_place.py --pblock 0.2`; 146063 = PROHIBIT probe | FAILED, each on a bug: blocked DSP LOCs (not PROHIBIT: 0 sites), empty IS_PLACED filter, PRIMITIVE_GROUP; fixed in turn (blocked.tsv, per-cell fallback) |
| 6b ⟲ 6a | **146077** | pblock check | DONE: 3072/3072 hard blocks placed, 16 child pblocks (PARENT pblock_dynamic_SLR0/1) of 4.56-5.31k SLICEs = 1.21-1.38x need (Vivado's own spread: 5.3-8.9k SLICEs) |
| 6c → 6b | 146078 FAILED ⟲ **146099** | chip test bench: hbp + engine logic pblocks (out/hbp/..._run_hbppb). 146078: DRC HDPR-18, phys_opt's BUFG cells were put in the engine pblocks (no BUFG range); BUFG* now excluded | DONE: kernel WNS **−1.438** (209.6 bench MHz vs control 295.3): far worse. Worst path is a 1-LUT walker FSM loop with 4.6 ns of routing (pblock detour). DROPPED |
- notes: tools/hbp/NOTES.md

## Thread I: DREAMPlaceFPGA (analytical placer, via RapidWright). Lever C
- **Mechanism:** a global analytical (GPU-capable) placement of the whole CU instead of Vivado's. Useful only if its
  placement routes to a better WNS than Vivado's own.
| stage | job / output | what | result |
|---|---|---|---|
| 1 | 145964 | build DREAMPlaceFPGA (CPU), 3 upstream fixes | DONE (~2.7 GB in ~/tools) |
| 2 → 1 | 145963 + GNL benchmark | RapidWright conversion; bundled gnl_2_4_3_1 end to end | GNL placed 57 s, routed clean |
| 3 → 2 | as shipped, v4_qc OOC CU | read our netlist | FAIL: 9.6 % of cells are unknown types (FDSE, SRL, MUXF7/8, CARRY8) |
| 4 → 3 | out/dreamplace/cu_vivado | control: Vivado place + route of the same CU, 2.6 ns | WNS −0.073 (13 failing) |
| 4b → 3 | out/dreamplace/cu_dpf | patched DPF: its 786 BRAM/DSP sites fixed, Vivado places the rest | WNS −0.118 (82 failing), route +40 % time. WORSE |
| 4c → 3 | out/dreamplace/cu_dpf_place (146016 dpfall) | DPF also places 255.6k LUT/FF cells | stopped at 88 min with no progress (1.7 % refused). FAIL |
- **Verdict: CLOSED.** It optimises wirelength only, with no xcu50 timing model, and can't legalise UltraScale+ slices
  (SRL, LUTRAM, carry, MUXF). Kept: tools/dreamplace/pr_cu.tcl (CU re-place/route A/B harness, ~25 min per run).
- notes: tools/dreamplace/NOTES.md

---

## Earlier threads (closed)
- **Pointer store in URAM (M2) → v4_ur** (lever E: frees BRAM for >16 engines): it.1-4 OOC, ⟲ 145621 at VCLK 2.7;
  cycle model 145573 (+0.5-0.8 % rounds). Exact, but −6 to −9 % OOC clock → **parked** until engines are small
  enough for >17 to fit. notes: designs/swg_v4_ur/NOTES.md
- **Per-CU pblocks (C1):** survey 145569, dry run 145561, relink 145562 → FAILED DRC (BRAM 99 % used; halves hold
  168/180 < 256 RAMB36). Its successor is thread H (hard blocks instead of rectangles).
- **Fill LUT breakdown (A1) → v4_qprobe** (decides which LUT cuts can pay, lever E): probes 145636 / 145640-145643
  (base / nocarry / notb / nosp), 145683 (nohold), 145684 (noq). Carry 0.6k, pointers 1.9k, s' 2.5k, hold 0.2k,
  query rings 0.3k; the V/U/X/Y core is ~13.3k (~52 LUT/PE). notes: designs/swg_v4_qprobe/NOTES.md

## Thread L: ideas from course_work (designs/COURSE_WORK_REVIEW.md), 2026-12-05
| stage | job | build / output | what | status |
|---|---|---|---|---|
| L1 | 146171 / 146172 / 146173 / **146177** | swg_v4_qg (csim / cosim / OOC / chip build after csim+cosim) | v4_qx + store read gated to the one needed bank (power) | csim PASS, cosim PASS; OOC 357 MHz but **+2.8k LUT, +1.4k FF/engine** (26.7k); chip 146177 **278.3 MHz** (qx 273.3; bundle mis-named swg_v2_pe256_nb4_nk6_L256 by a stale BUILD_NAME, renamed to swg_v4_qg_pe256_nb4_nk4_L256; contents NK=4 verified) -> card power check |
| L2 | 146174 / 146175 / 146176 / **146178** | swg_v4_qf (csim / cosim / OOC / chip) | v4_qx + FillLoop pipeline style=frp (worst path = fill enable) | csim/cosim PASS; OOC netlist **identical to qx** (HLS ignored style=frp on the hls::task loop); chip 146178 CANCELLED. Dropped |
| L3 | 146179 / 146180 / 146181 / **146182** | swg_v4_rl (csim / cosim / OOC / chip) | v4_qx + bin flag relocation, 3-bit pointers, 48 RAMB36/engine | csim PASS (46, mutants caught), cosim PASS; **OOC 358 MHz (qx 359), RAMB36/CU 272 -> 208, LUT/engine 23.9k -> 23.0k, FF/CU 152k -> 143k**; chip 146182 **293.5 MHz** (qx 273.3, +7.4 %) -> card: power sweep, then run at the power-safe clock |
| L3c | card (node08, no slurm) 2026-12-05 | out/power_sweep/swg_v4_rl_pe256_nb4_nk4_L256, log out/power_sweep_rl.log | rl power sweep 200/230/250 MHz (tools/power_sweep.sh, guard on, parked on vadd; host + data reused from qx: identical host sources). Card had another user's idle xclbin (seq_align_multiple_static, 60 W idle) loaded; overwritten on user instruction | DONE, all rc=0, no guard trip: load 54.2 / 57.8 / **60.5 W** (qx 51.4 / 57.6 / 62.2), 12V peak 4.27 / 4.57 / 4.78 A, FPGA 71 / 64 / 58 C (card started hot from the other design, cooling during the sweep, so rl's 200 MHz point is inflated). At 250 MHz rl is -1.7 W vs qx while 5 C hotter. Parked on vadd (15.8 W) |
| L3d | card (node08) 2026-12-05 | dist/swg_v4_rl_pe256_nb4_nk4_L256_clk275, results/card/swg_v4_rl_pe256_nb4_nk4_L256_clk275, log out/card_rl_clk275.log | full card benchmark of rl capped at 275 MHz (xclbin_setclk; projected ~65.5 W sustained = qx's budget at 273.3 MHz), guard on, parked after | DONE: **tput 1,105.4 GCUPS EXACT (new best, qx 1,082.8)**; correct_mix/adv/edge/affedge EXACT; guard peak 58.9 W, 12V 4.67 A, FPGA 54 C; parked on vadd |
| L3e | card (node08) 2026-12-05 | dist/swg_v4_rl_pe256_nb4_nk4_L256_clk285, results/card/swg_v4_rl_pe256_nb4_nk4_L256_clk285, log out/card_rl_clk285.log | full card benchmark at 285 MHz (275 peaked at 58.9 W: ~7 W headroom; projected peak ~61 W), guard on | NOT RUN: blocked by the permission check, waiting for user approval |
| L3f | card (node08) 2026-12-05 | dist/swg_v4_rl_pe256_nb4_nk4_L256 (uncapped, 293.5 MHz), results/card/swg_v4_rl_pe256_nb4_nk4_L256, log out/card_rl_full.log | full card benchmark at the full chip clock (user request; projected peak ~62.6 W), guard on, parked after | DONE: **tput 1,162.9 GCUPS EXACT (new best, +7.4 % over qx 1,082.8)**; correct_mix 726.0 / adv 616.0 / edge 13.0 / affedge 331.7 GCUPS, all EXACT; guard peak 55.7 W, 12V 4.43 A, FPGA 45 C (card started cool: lower leakage than the 275 run); no trip; parked on vadd |
| L4 | **146260** | swg_v4_rl_pe256_nb4_nk4_L256_impx | relink of the rl XO with the impx settings (AggressiveExplore phys_opt / route + post-route phys_opt) and SAVE_DCP=1 | DONE: **kernel clock met at 300 MHz, no auto-scaling** (rl plain 293.5); hbm_aclk 450. Card run L4c |
| L5 | export **146275**, relink **146276** | swg_v4_rl_pe256_nb4_nk4_L256_hbp; log logs/hbp_chain_swg_v4_rl_pe256_nb4_nk4_L256_hbp.log | hard-block placement (2,816 RAMB/DSP sites fixed) + impx settings, CARD=0 | DONE: **294.8 MHz**, below impx alone (300): compacting the blocks does not help rl once BRAM is no longer full. Not run on the card |
| L6 | **146261** | swg_v4_rl_pe256_nb5_nk4_L256 (preset v4_rl5) | rl with 5 engines per CU (20 total) | FAILED at HLS: FAST_TBOUT=3 static_assert, N_BLOCKS must be a power of two (fast.h). Preset replaced by v4_rl20 |
| L6b | **146268** | swg_v4_rl_pe256_nb2_nk10_L256 (preset v4_rl20) | rl with 20 engines as 2 x 10 CUs | FAILED at link: 'run out of port connections on /hmss_0, all 33 used'. Each CU has 4 m_axi bundles (gmem0 querys, gmem3 references, gmem1 lengths/penalties, gmem2 out): 40 > 32 |
| L7 | **146269** / 146270 / 146271 / **146272** | swg_v4_rm (csim / csynth / OOC / chip build), build swg_v4_rm_pe256_nb2_nk10_L256 (preset v4_rm20) | v4_rl + references on the gmem1 bundle: 3 ports per CU, 20 engines = 2 x 10 CUs on 30 ports | csim PASS (46 runs); csynth done; OOC (NB2 CU) 346 MHz, 25.0k LUT/engine; chip build 146272 **FAILED at route: 'not legally routed, 41,287 node overlaps'** in the HBM switch (hmss_0 path_12 slices): 30 ports + 10 CUs congest the HBM region of SLR0 |
| L7b | **146273** | swg_v4_rm cosim (preset v4_rm) | interface change -> cosim | COSIM PASS |
| L4c | card (node08) 2026-12-06 | results/card/swg_v4_rl_pe256_nb4_nk4_L256_impx, log out/card_rl_impx.log | full card benchmark of the 300 MHz impx bundle, guard on | **FAILED in tput**: correct_mix 682.4 / adv 691.9 / edge 11.3 / affedge 300.0 GCUPS all EXACT; tput ran ~11 ms passes then host Bus error. dmesg: AXI firewall 5 **DATA_H2C tripped** (status 0x100010), driver cleared it and PCI-reset the card. No clock-stop / critical power event this time; guard peak 57.8 W, 4.60 A, 47 C (no trip). Timing fully met (WNS 0.000, hold +0.007). Same signature as the v4_qc impx build. Card recovered by itself, parked on vadd (14.8 W). Not retried |

## Thread M: toward 1.5 TCUPS (designs/PLAN_1p5T.md), 2026-12-06
| stage | job | output | what | status |
|---|---|---|---|---|
| M1 | **146285** | out/power/rl_impx/power.rpt | Vivado power, rl impx routed DCP, vectorless, depth 4 | DONE: on-chip 44.9 W at 300 MHz: kernels 4 x ~5.87 W = 23.5 W, hmss (HBM switch) 9.4 W, blp (shell) 8.4 W; by type: signals 10.2, CLB logic 7.8, HBM 6.7, clocks 5.6, GTY 4.4, DSP 3.0, BRAM 2.8 (whole chip), static 3.3 W. Depth 4 stops at the CU, rerun deeper (M1b) |
| M1b | 146288 (cancelled: bad empty arg) -> **146289** | out/power/rl_impx_d9/power.rpt | same at depth 9, toggle 12.5 % | DONE: per CU 5.81 W, of which the 4 FillTasks 1.20-1.39 W each (fill + pointer gen + deskew + BRAM store are one flat module), walkers / loaders / gather / AXI < 0.4 W per CU. Chip-wide: BRAM 2.80 W (kernel stores ~2.26 W), shift registers (deskew) 0.48 W, DSP 2.99 W (the column-carry max, 128 DSP/engine), clocks 5.58, signals 10.07, LUT logic 5.79 W. Pointer-related share of the fill ~3.7 of 20.7 W = **~18 %** |
| M4 | **146287** | logs/band_model-146287.out | band model, all datasets, W 16/24/32/48, column-max bounds | DONE, every certified path exact. Certified at W=32 / W=48: mix 98.3 / 99.7 %, adv 91.9 / 97.0 %, edge 100 / 100 %, affedge 95.0 / 95.7 %, **tput (random pairs) 52.6 / 88.6 %**. Band cells at W=48: 21-35 % of the matrix, x2 recurrences |
| M2 | card (node08) | out/power_sweep/swg_v4_rl_pe256_nb4_nk4_L256_hbm{450,300,200}, log out/power_sweep_rl_hbm.log | kernel 250 MHz, hbm_aclk 450 / 300 / 200, 10 s sustained each | DONE, no trip, parked: idle 26.7 / 26.3 / 25.9 W; load 57.8 / 57.3 / 57.1 W (FPGA 40 / 43 / 45 C, so the true saving is ~1 W at most); kernel GCUPS 984.3 / 959.6 / 960.3 (**-2.5 %** below 450 MHz: the loaders feel HBM latency). Not worth it: -2.5 % throughput for ~-1.5 % power. hbm_aclk stays 450 |
| M3 | **146286** | swg_v4_rl_pe256_nb4_nk4_L256_popt | relink of the rl XO with power_opt_design enabled (plain settings otherwise, no impx) | PENDING |
| M5 | **146290** | out/power/rl_dsp/dsp_props.txt | DSP48E2 attributes of the rl impx DCP (tcl/dsp_props.tcl) | DONE: USE_MULT NONE 2,048, no A/B/C regs, PREG 1, SIMD ONE48 (no gain from FOUR12: guard bits already stop carries). Per-engine power split failed (report_power has no -cells). Max-tracker lever <= ~1.5 W, parked |
| M6 | **146291** | swg_v4_rl_pe256_nb4_nk4_L256_hbmc | relink of the rl XO with HBMMAP=compact (all CUs on HBM[0..2]: 2 MCs) -> card A/B at 250 MHz | PENDING |
| M7 | **146292** -> **146293** | swg_v4_mx2_xo (XO, kernel seq_align_b2, NB2) -> swg_v4_mx_pe256_nb4x4_nb2x2_L256 | mixed CUs: 4 x NB4 + 2 x NB2 (v4_rm), 20 engines, 10 per SLR, 18 HBM ports | DONE (11 h 19 min): xclbin built, auto-scaled to **221.2 MHz** (rl 16 engines: 293.5); vectorless power 67.0 W vs 63 W budget. Projection 20 x 256 x 221.2 x 0.97 ~ 1,099 GCUPS, below rl 1,162.9: the 20-engine placement loses more clock than the 4 extra engines add -> card check M10 |
| M7h | card (node08) | results/card/swg_v4_rl_pe256_nb4_nk4_L256_newhost, log out/card_rl_newhost.log | regression: rl bundle with the per-CU-NB host (--cus default) | DONE: all 5 sets EXACT, **tput 1,164.3 GCUPS** (old host 1,162.9); peak 56.5 W, 4.50 A, 49 C; parked. New host OK |
| M3b | 146286 slurm (link) | builds/swg_v4_rl_pe256_nb4_nk4_L256_popt | rl XO relinked with power_opt_design | DONE 4 h 31 m: 293.5 MHz (same as rl) |
| M6b | 146291 slurm (link) | builds/swg_v4_rl_pe256_nb4_nk4_L256_hbmc | rl XO relinked with HBMMAP=compact (all 4 CUs on HBM[0..2]) | DONE 4 h 07 m: 300 MHz met |
| M8a | card (node08) | out/power_sweep/swg_v4_rl_pe256_nb4_nk4_L256_hbm450 (M2 copy kept as ..._hbm450_M2), log out/power_sweep_M8.log | rl baseline rerun, 250 MHz, 10 s sustained, guard on | DONE: idle 26.8 W, load 57.8 W (peak 57.9, 4.58 A, 41 C), 973.7 kernel GCUPS (matches M2) |
| M8b | card (node08) | out/power_sweep/swg_v4_rl_pe256_nb4_nk4_L256_hbmc, same log | compact HBM map, 250 MHz | DONE: idle 27.0 W, load 56.0 W (4.46 A, 43 C) but **625.2 kernel GCUPS (-36 %)**, CU spread 7.6 ms vs 0.2: the 4 CUs serialise on 3 shared HBM channels. ~46 pJ/cell above idle vs ~32. **Dropped** |
| M8c | card (node08) | out/power_sweep/swg_v4_rl_pe256_nb4_nk4_L256_popt, same log | power_opt_design relink, 250 MHz | DONE: idle 27.2 W, load 58.7 W (4.65 A, 45 C), 985.9 kernel GCUPS. +0.9 W vs M8a at +4 C (~+1.4 W leakage at ~0.35 W/C) -> no measurable saving. **Dropped**; parked on vadd |
| M8d | card (node08) | results/card/swg_v4_rl_pe256_nb4_nk4_L256_hbmc, log out/card_rl_hbmc300.log | compact HBM build at its full 300 MHz (user request), full correctness + tput, guard on | DONE: all 5 sets EXACT, **tput 659.5 GCUPS** (rl 1,162.9 at 293.5); peak 57.7 W, 4.61 A, 46 C; parked. Confirms the HBM-channel bottleneck: 300 MHz cannot recover the -36 % |
| M9 | card (node08) | out/power_sweep/swg_v4_rl_pe256_nb4_nk4_L256/293.*, log out/power_sweep_M9.log | rl sustained power at full clock: setclk 293 MHz (0.5 below routed 293.5, timing-safe), idle 3 s + 10 s back-to-back kernel passes, guard on, for GCUPS/W | DONE, no trip, parked: idle 28.2 W, **load mean 65.1 W, peak 65.4 W, 12V 5.18 A** (guard 5.2 A), FPGA 41 C, 890 passes, 1,098.6 kernel GCUPS (sustain mode). The 55.7 W 'peak' of the full runs (L3f) came from runs with host gaps; sustained, 16 engines at full clock already sit at the slot limit. Efficiency 16.9 GCUPS/W board (1,098.6 / 65.1), 29.8 GCUPS/W above idle (~34 pJ/cell). Consequence: more engines only pay at lower clock unless energy per cell falls |
| R1 | **146313** (vivado_tcl, node06) | tcl/layout_analysis.tcl on builds/swg_v4_rl_pe256_nb4_nk4_L256_impx/impl/routed.dcp -> out/layout/rl_impx/ | layout analysis for reports/swg_report.html: site grid, placed cells per module per bin, per-module bounding boxes, worst 2000 setup paths | CANCELLED at 3 h 02 m (2026-12-07): still in the per-cell binning loop; superseded by R1b and the R1c probe |
| R1b | **146314** -> **146315** (vivado_tcl, 8 h limit) | tcl/layout_analysis.tcl (progress log in <out>/progress.txt; site->RPM map reused from the grid pass instead of get_sites on every used site; RAMB18 sites included) -> out/layout/rl_impx_b/ | same analysis as R1, faster; R1 gives no progress output (stdout goes through tail) and may hit its 5 h limit | 146314 FAILED in 4 s (relative TCL path; the job runs in a scratch dir), resubmitted with absolute paths as 146315: CANCELLED after 50 min, still binning (same global-variable cost, see R1c) |
| R1c | **146316** (vivado_tcl, 1 h) | tcl/layout_probe.tcl on the same routed DCP -> out/layout/probe.txt | timing probe of the layout loop: get_cells/get_property cost, foreach over Vivado vs plain lists, lindex, file dirname, dict exists, regexp (20k cells each) | DONE 20 min: get_cells 19.5 s, get_property x3 21.4 s, foreach 20k 34 ms, file dirname/regexp 20k ~0.24 s, but **lindex on a 1.4 M-element global list ~190 ms per call** (a full copy on every read of a large global). The analysis loop reads large global dicts every iteration -> hours. Fix: run everything inside a proc (local variables) |
| R1d | **146317** (vivado_tcl, 4 h) | tcl/layout_analysis.tcl with all work inside proc main -> out/layout/rl_impx_c/ | layout analysis, fixed | CANCELLED after 22 min of binning without a 200k mark: the proc did not help, so the cost is reading any large dict/list value, not only globals |
| R1e | **146318** (vivado_tcl, 4 h) | tcl/layout_analysis.tcl with Tcl arrays instead of dicts (element reads do not copy the container) -> out/layout/rl_impx_c/ | layout analysis | DONE for the data: grid 9 s (was 2 min), **all 1,465,969 cells binned in 2 min** (200k per 16 s), 2000 paths in 3.5 min. But every kernel cell landed in cuN/ctrl_other: the module patterns lost their backslashes (unbraced list elements, \d -> d), so no per-engine groups |
| R1f | **146319** (vivado_tcl, 2 h) | same, module patterns braced; WalkTask_b_s and words_b_s groups added -> out/layout/rl_impx_d/ | layout analysis with per-engine groups | CANCELLED while loading: R1e's sites.csv also had only 949 RAMB36 sites (= the used ones; free 36 Kb sites report RAMBFIFO36), so BRAM per clock region read >90 % almost everywhere |
| R1g | **146320** (vivado_tcl, 2 h) | R1f + all RAMB* site types (RAMB36/RAMBFIFO36 = capacity) -> out/layout/rl_impx_d/ | layout analysis | DONE 17 min: 1,344 RAMB36 sites, 16 fills + 32 walkers grouped. Engines span 6-15 clock regions (median 10); 6 walkers > 1 CR from their fill; CU 2/4 and CU 1/3 interleave (436 / 330 mixed bins); worst 200 paths: 79 words-FIFO addr (fanout ~100, SRL16E) -> walker, 60 walker -> outs FIFO, 42 inside fills (longest: fanout-353 in_tok broadcast across cu2/FillTask_3); 23 CRs with BRAM > 90 %. In reports/swg_report.html |
| M10 | card (node08) 2026-12-07 | dist/swg_v4_mx_pe256_nb4x4_nb2x2_L256 (221.2 MHz), results/card/swg_v4_mx_pe256_nb4x4_nb2x2_L256, log out/card_mx_221.log | mixed 20-engine build (M7) full card benchmark at its routed clock, guard on, parked after | DONE: **tput 882.8 GCUPS EXACT** (projection 1,099 at 221.2 MHz; rl 1,162.9); correct_mix 650.7 / adv 615.0 / edge 9.2 / affedge 258.1, all EXACT; guard peak 57.1 W, 12V 4.52 A, FPGA 51 C; parked on vadd. 80 % of the clock x engines projection: the two NB2 CUs / uneven host split leave engines idle. Mixed build closed (no gain) |
| W1 | **146339** (csim) | designs/swg_v4_wf2 | user request: FAST_WF2-style fill on rl, 2 columns per PE per stream turn (2 cells / PE / clock with the C-slow kept) | CSIM_FAIL (max cell wrong): two bugs found with a 32-pair debug csim (out/wf2dbg, jobs 146340-146343): B clamp read xu[i-1] after the commit loop overwrote it; q_next overwritten by the next pair of the stream (a pair now lasts SL/2 turns, the token SPE turns) -> per-parity q_next. Both fixed, debug case exact |
| W1b | **146344** (csim) + **146345** (OOC) | designs/swg_v4_wf2 (fixed) | full csim gate rerun; OOC NB4 in parallel (Fmax, LUT / DSP per engine) | csim **CSIM_PASS (46 runs, all mutants caught)**; OOC: **322 MHz** (rl 358, -10 %); fill per engine 37.1k LUT / 51.8k FF / 255 DSP (rl 17.3k / 30.9k / 128); per cell-per-clock LUT +7 %, FF -16 %; CU 172k LUT (16 engines ~79 % of the chip) |
| W1c | **146346** (cosim) | swg_v4_wf2 | cosim pe64 mix n50 | **COSIM_PASS** (0 mismatches) |
| W1d | **146517** (chip build) | preset v4_wf2_12 (NB2 x NK6 = 12 engines, 3 CUs per SLR) | chip build for a guarded card run: power-bound card, so the question is energy per cell vs rl | **FAILED at route** after 9.6 h: "Design is not legally routed, 981,022 node overlaps" (placer warned the LUTs may not suffice); severe congestion, not marginal |
| W1e | **146865** (chip build) | preset v4_wf2_10 (NB2 x NK5 = 10 engines, 5,120 cells / clock) | largest wf2 that could plausibly route; beats rl only above ~235 MHz on the chip and within the power cap | **FAILED at route**: "not routable, global congestion level 7" (route_design stopped at initial routing). wf2 closed: no size that routes on the U50 beats rl |
| P1 | card (node08) | results/card/swg_v4_rl_pe256_nb4_nk4_L256_hbp, log out/card_rl_hbp.log | rl hbp bundle (294.8 MHz, in timing, never run) with the guard raised to the U50 card rating: PMAX 75 W, I12MAX 6.25 A, TMAX 85 C (user 2026-12-09: runs that beat the best may use more than 66 W). Expect ~1,168 GCUPS (+0.4 %) | **CRASHED in tput**: mix 673.0 / adv 692.1 / edge 10.1 / affedge 283.9 GCUPS all EXACT, then the 200k-pair tput died (host Bus error) after many normal ~11.2 ms passes; dmesg: AXI firewall trip + PCI reset, exactly the impx failure (L4c). Guard peak only **57.1 W**, 4.55 A, 47 C: not power. Card recovered, parked on vadd by hand (14.9 W). Common factor of all three crashes (qc impx, rl impx, rl hbp): the impx link settings |
| P1b | card dmesg (node08) | analysis of the P1 crash | why the card crashed | AXI Firewall 5 = **ep_firewall_data_h2c** (host DMA path into card memory), status 0x100010 = **ERRS_RID + ERRS_BRESP** (XRT firewall.c bit table): the memory side returned a read with an unknown ID and a bad write response, i.e. corrupted AXI responses, not a timeout and not power (57.1 W). Driver then reset the card; the host's mapped buffers vanished -> Bus error. Crashing bundles: qc hbp 292.7, qc impx, rl impx 300, rl hbp 294.8 (all link-time impx/hbp, all crash after 12-14 tput passes); impx at 243 MHz (B1) and plain rl 293.5, plain hbmc 300 (low HBM traffic) ran clean. Leading hypothesis: a marginal path in the HBM/DMA interconnect of the aggressively re-optimised links (hbm_aclk slack was only +0.02-0.04 ns) failing under full HBM load; not proven |
| F2 | **146971** (relink) | swg_v4_rl_pe256_nb4_nk4_L256_fo: rl XO + tcl/fanout_rl.tcl (post-place phys_opt -force_replication_on_nets on words-FIFO addr_reg and fill in_tok_reg) | placement fix for the two worst-path classes of R1g (79 + 42 of the worst 200 paths); plain link settings (no impx) | DONE: replication applied (128 nets, e.g. addr fanout 102), but chip **290.6 MHz** (rl 293.5), hbm_aclk 442: the same class stays worst (60 of 200 from addr_reg_replica; path = addr -> SRL16E -> 6 LUT levels, 75 % route). Logic depth, not fanout. NOT KEPT |
| F1 | **146972** (relink) | swg_v4_rl_pe256_nb4_nk4_L256_fpcu: rl XO + FLOORPLAN=cu (one pblock per CU, half an SLR each) | placement fix for interleaved CUs / scattered engines (R1g); C1 failed DRC at 99 % BRAM, rl uses 57 % | **FAILED** at place DRC: HDPR-18 (opt_design's BUFGCE cells inside CU pblocks) and UTLZ-1 (pb_cu3 = right half of SLR0: 336 BRAM sites, CU needs 384) |
| F1b | **147000** (relink) | swg_v4_rl_pe256_nb4_nk4_L256_fpcu2: FLOORPLAN=cu, FP_SPLIT0=3 (SLR0 split at X3), BUFG* primitives left in the parent pblock | F1 made legal | **FAILED** place DRC: BUFG fix worked, but pb_cu4 (right half of SLR1) has 360 of the 384 BRAM sites needed (F1 had flagged both pb_cu3 and pb_cu4) |
| F1c | **147020** (relink) | swg_v4_rl_pe256_nb4_nk4_L256_fpcu3: FLOORPLAN=cu, FP_SPLIT0=3, FP_SPLIT1=3 | F1b with SLR1 split at X3 too | DONE: placed legally, chip **290.2 MHz** (rl 293.5); words class still worst (66 of 200). CU pblocks do not help: NOT KEPT |
| F3 | csim **147001**, csynth 147002, OOC **147003**, build **147004**, cosim **147005** | designs/swg_v4_wk (preset v4_wk) | rl + walker packet register: FIFO -> pk -> window, cuts the SRL + addr out of the worst path class | csim **CSIM_PASS (46 runs, all mutants caught**; the one "Aborted" line is a mutant run, as in rl 146179 / 146344); cosim **COSIM_PASS** (0 mismatches); OOC 147003: **358 MHz** (= rl), CU 92.6k LUT (rl 92.1k), WalkTask worst slack -0.191 vs rl -0.152 at the OOC target (OOC has no chip-scale routing, so the SRL path was not its limit); chip 147004: **300 MHz met** (target; auto-scale would allow 300.9), words-FIFO class gone from the worst 200 (rl: 70) | 
| F3b | card (node08) | results/card/swg_v4_wk_pe256_nb4_nk4_L256, log out/card_wk.log | wk at 300 MHz, plain link, guard 75 W / 6.25 A | **NEW BEST: tput 1,202.8 GCUPS EXACT** (+3.4 % over rl 1,162.9); mix 713.1 / adv 633.5 / edge 9.4 / affedge 331.3 all EXACT; guard peak 57.1 W, 4.55 A, 46 C; no crash at 300 MHz with the plain link (hbm_aclk 450); parked on vadd |
| F3c | **147065** cancelled (preset FREQ overrides env) -> **147066** | swg_v4_wk_pe256_nb4_nk4_L256_f330: wk XO relinked with --kernel_frequency 0:330 | find wk's real chip ceiling (300 was only the target) | **INVALID**: impl ran the kernel clock at ~106 MHz (kernel WNS +1.216 ns, pulse-width slack 4.3 ns => ~9.4 ns period), so `--kernel_frequency 0:330` on a reused XO did not set a 330 MHz target; auto-scaled to 106.5 MHz. Not rerun: the 300 MHz build already reports a 300.9 MHz ceiling |
| F4a | **147072** (relink) | swg_v4_wk_pe256_nb4_nk4_L256_fpcu: wk XO + FLOORPLAN=cu, FP_SPLIT0=3, FP_SPLIT1=3 | user: CU regions + the other fixes. On rl, F1c lost 3.3 MHz because the limit (words FIFO, inside an engine) was untouched by CU regions; on wk the worst 200 now include 38 paths in the HBM switch (hmss_0) and 16 in the shell host interface, which CU regions + the matching HBM port map (right-half CUs on HBM 16+) may shorten | DONE: chip **296.2 MHz** (wk alone 300), hbm_aclk 430.2 (450 needed); worst 200 now 89 in hmss_0 (HBM switch) + 111 hidden: the regions push the CU-to-HBM traffic onto longer switch paths. NOT KEPT. CU regions lose on both rl and wk |

## Housekeeping
- 145934 salvage of the v4_qc bundle (thread A stage 5).
- 145943-145947: delete stale build scratch on node03/06/07 (145944-145946 DONE; 145943, 145947 PENDING).
- 2026-12-04 cleanup (user request, nothing running): **146163-146169** one job per node01-07 deleting /scratch/$USER/swg
  (freed node02 2.4G, node03 7.0G incl. cancelled un20, node06 14G, node07 43M; node01/04/05 had none).
  /home: deleted routed .dcp/.edf/.xclbin in builds/ (kept v4_qx best + vadd park xclbin; xclbins remain in
  dist/*.tar.gz), failed/aborted build dirs (un18, un20, ur, un NB6), extracted dist/ dirs, clock-lowered bundles
  (regenerate: tools/xclbin_setclk.sh), out/ checkpoints, raw kernel dumps, csim/csynth/hlsdiag work dirs, and the
  gitignored bulk of results/card/* except v4_qx (data, host binaries, bundle copies). Quota 91.6 -> 80.8 GB.

## Board check after the U50 power/thermal shutdown (2026-12-04)
- Board reset by an admin around 05:40 UTC: firewall GOOD, FPGA 33 °C, 11.7 W idle.
| job | what | result |
|---|---|---|
| **146140** | tools/vadd: minimal vector add (1 CU, HBM[0..2]) build, then run on the U50 (tools/vadd/run.sh) with power / temperature / firewall before and after | DONE: build OK; first runs lost the DMA interrupt, after the lab restart 1K and 16M PASS (see CARD_FAILURE.md) |
| U1 | report (no job) | builds/swg_v4_wk_pe256_nb4_nk4_L256 routed reports | utilisation audit of the best build (user: is the FPGA used properly?) | chip: LUT 511k / 871k (58.7 %), FF 791k (45.4 %), **CLB sites occupied 92 % (SLR0) / 88 % (SLR1)**, BRAM 949 / 1344 (70.6 %), DSP 2052 / 5952 (34.5 %), URAM 76 / 640 (11.9 %). Kernel = 4 CUs x ~92k LUT / 144k FF / 192 RAMB36 / 512 DSP; fill = ~88 % of an engine's LUT, ~96 % of its FF (68 LUT + 121 FF per PE). Compute efficiency: 1,202.8 of 16 x 256 x 300 = 1,228.8 GCUPS peak = **97.9 %**. Binding limits: CLB sites / routing (spread placement) and power; DSP, URAM, part of BRAM idle |
| F5a-c | **147128 / 147129 / 147130** (relinks) | wk XO with placer directive Explore / ExtraTimingOpt / AltSpreadLogic_medium (PLACE_OVERRIDE) | free-placement alternatives to SSI_SpreadLogic_high (CLB sites 88-92 % occupied at 59 % LUT: spreading lengthens nets) | F5a 147128 **DONE**: Explore, kernel ceiling 300.8 MHz (wk 300.9); 300 target caps the xclbin at 300 -> same XO, 4,096 × 300 × 0.979 = 1,202.8 = wk: no gain, not card-run (placement ceiling only useful as a KCLK candidate). F5c 147130 **DONE**: AltSpreadLogic_medium, xclbin **298.7 MHz**; same wk XO (same 4,096 PEs, 1 cell/PE/clock) -> 4,096 × 298.7 × 0.979 = **1,197.6 < 1,202.8**: not card-run. F5b 147129 **DONE**: ExtraTimingOpt, kernel ceiling **300.1 MHz**, capped at the 300 target -> same wk XO, 4,096 × 300 × 0.979 = **1,202.8 = wk**: no gain, not card-run |
| F5d | **147131** (full build) | swg_v4_wk_..._h340: wk with HLS + link target 340 MHz (FREQ_OVERRIDE, new in config.sh) | HLS schedules the non-recurrence logic for 340 MHz (more pipeline registers); the honest way to aim above 300 (F3c's link-only option failed) | **DONE**: kernel clock **298 MHz** (the 340 HLS target did not help routing). Same PE count: 4,096 × 298 × 0.979 = **1,195.0 < 1,202.8**: not card-run |
| F6 | csim **147132**, csynth 147133, OOC **147134**, build **147135**, cosim **147136** | designs/swg_v4_wk2 (preset v4_wk2) | wk + walker output register: outs FIFO WE from a register (48 of wk's worst 200 paths) | csim 147132 **CSIM_PASS (46 runs)**, cosim 147136 **COSIM_PASS** (0 mismatches); csynth 147133 done; **OOC 147134: CU Fmax 388 MHz vs wk 358 (same LUTs, 92,552)**; build 147135 (300 target) **DONE**: ceiling 300.1 -> 300 MHz; 4,096 × 300 × eff(wk2, unmeasured) = 1,202.8 if eff = 0.979: no clock gain at 300, so card-run only K2/K4 (wk2 at 330); wk2 XO also in K2/K4 at a real 330 target |
| P2 | card (node08) | out/power_sweep/swg_v4_wk_pe256_nb4_nk4_L256/300.*, log out/power_sweep_wk300.log | wk sustained power at 300 MHz, 10 s, guard 75 W / 6.25 A (tools/power_sweep.sh now passes PMAX / I12MAX / TMAX) | DONE, no trip, parked: idle 28.2 W, **load mean 65.8 W, peak 66.0 W, 12V 5.23 A** (would have tripped the old 5.2 A guard), FPGA 39 C, 919 passes. Dynamic 37.6 W for 1,202.8 GCUPS (~31 pJ/cell, rl ~32). Headroom to 75 W: ~9 W, i.e. ~+24 % dynamic power for more clock or PEs |
| C1-C5 | **147158 / 147159 / 147160 / 147161 / 147162** (relinks) | wk XO, link target **330 MHz** (LINK_FREQ, new: --clock.defaultFreqHz) + C1 nothing else / C2 impx / C3 fanout_rl.tcl / C4 impx + fanout / C5 impx + fanout + CU regions (FP_SPLIT 3/3) | user 2026-12-10: judge only by card GCUPS, combine levers instead of gating on one, retry the small ones. Every link so far targeted the platform default 300 MHz, so no relink could report above 300 (F5a-c and F5d too: F5d's 340 is the HLS target only); impx, fanout and CU regions were each judged alone on rl at a 300 target where the differences (-3 to +2 %) are inside the ~3 % run noise | TARGET WAS 300 (P3). C1 cancelled. **DONE**: C2 impx ceiling 300.9 -> 300; C3 fanout **293 MHz**; C4 impx+fanout ceiling **301.9** -> 300; C5 +CU regions ceiling 300.7 -> 300. Same wk XO: C2/C4/C5 = 4,096 × 300 × 0.979 = 1,202.8 = wk (capped), C3 = 4,096 × 293 × 0.979 = 1,174.9 < 1,202.8. None card-run; C4's 301.9 ceiling (best at 300) is why impx+fanout went into K3/K4 |
| P3 | **147174** (no temps, void) -> **147175** (link probe to vpl.config_hw_runs) | slurm/clk_probe.sh: wk XO linked with A --clock.freqHz 330M:CUs / B --kernel_frequency 330 / C --clock.default_freqhz 330M / D --kernel_frequency 0:330 | which link option actually moves the implementation kernel clock | DONE: only B and D give kernel_clock_freqs {is_user_set true, freq 330}; A and C give {false, 300}. Vitis writes the B/D constraint in _vpl_post_init.tcl (write_user_impl_clock_constraint) from the clock-wizard solver, which gave the 100 MHz (10 ns) clk_kernel_00_unbuffered_net seen in F3c -> fix: KCLK |
| K1-K4 | **147177 / 147178 / 147179 / 147180** (relinks) | KCLK=330 (new in build.sh: --kernel_frequency 0:330 + OPT_DESIGN pre-hook tcl/kclk_override.tcl.in that re-creates clk_kernel_00_unbuffered_net at x33/10 of the 100 MHz MMCM input). K1 wk XO / K2 wk2 XO / K3 wk + impx + fanout_rl / K4 wk2 + impx + fanout_rl | first links that really target above 300; the auto-scaler gives min(330, routed ceiling) as the xclbin clock, so the result is timing-closed. Check "kclk_override: after period 3.03" in the impl log at opt_design | **DONE, all four beat wk on paper.** Hook verified (10.000 -> 3.030 ns). xclbin kernel clocks: K1 wk **312.5**, K2 wk2 **309.3**, K3 wk+impx+fanout **329.8**, K4 wk2+impx+fanout **330.0 (full target met)**. Expected at 0.979: K1 4,096 × 312.5 × 0.979 = 1,253.1; K2 1,240.3; K3 **1,322.5**; K4 **1,323.3** (wk2 eff unmeasured) vs 1,202.8. **CARD: all four crash in tput (no official GCUPS).** Correctness sets EXACT on all four; the full 200k-pair warm-up output is EXACT (0 mismatches) on all four; then a host crash after 8-13 of 23 passes (K3 'unable to sync BO' + AXI firewall 5 data_h2c trip + card reset; K1/K2/K4 SIGBUS). Repeats (K1, K4 retried: same). Not the guard (peaks 60-62 W, 46-52 C, no GUARD_TRIP). Not the card (wk recheck 12:44 tput EXACT **1,203.1**). Not lost CDC constraints (K1 vs wk clock_interaction identical: same Max Delay Datapath Only exceptions, positive slack). cu_done estimates (calibrated: wk 1,202.5 est vs 1,203.1 official): K1 1,248, K2 1,225, K3 1,298, K4 1,324 (unofficial, not results). Clock probes (xclbin DATA_CLK lowered with xclbinutil, run/card_clk_sweep.sh, never above routed): **K1 @300 EXACT 1,201.6, 23/23**; **K3 @305/310/315/320 all crash** (routed 329.8). => any DATA clock (aclk_kernel_00) above 300 MHz fails on the card regardless of routed slack: the platform data-clock domain (shell memory interconnect) is not usable above 300. KCLK on clock 0 is a dead end; next: put the CU on aclk_kernel_01 |
| R2 | **147169** (relink) -> **147170** (vivado_tcl) | swg_v4_wk_pe256_nb4_nk4_L256_dcp: wk XO, plain link, SAVE_DCP=1 (same inputs and settings as 147004, so the same placement is expected; the 147004 checkpoint was not kept) -> tcl/layout_analysis.tcl -> out/layout/wk/ | layout of the best design for reports/swg_v4_wk_microarch.html (user: use the best design's layout, as in the main report, which shows rl) | **DONE**: relink ceiling 300.9 -> 300 (same as wk, 4,096 × 300 × 0.979 = 1,202.8: a layout reference, not a candidate); layout 147170 COMPLETED (17 min) -> out/layout/wk/ |
| P4 | **147279** (probe, 18 s) | link probe: CU on platform clock id 1 (aclk_kernel_01, KERNEL 500): E --clock.defaultId 1, F --clock.id 1:CUs, both with --kernel_frequency 0:300\|1:330 | K1-K4 crash on the card above 300 MHz DATA clock; try the other scalable clock | **FAIL (tool)**: cfgen 83-2244 "clock id 1 is not a fixed clock. Only fixed clocks can be used as reference clocks to generate additional clocks. Clock ids for fixed clocks are {2}". K5/K6 (147280/147281, same option) **cancelled** before start. Next: P5 |
| P5 | **147282** (probe) | link probe: CU clock generated from fixed clock 2: G --clock.freqHz 330M:CUs / H --clock.id 2:CUs + freqHz / I --clock.default_clock_id 2 + default_freqhz 330M | the route the cfgen message names: a separate CU clock (own MMCM), interconnect stays on DATA 300 | **DONE** (all rc=0 to create_project). cfgraph: G has ap_clk 330 with **no** refClockId (attribute only, as P3); H and I have `xd:refClockId="2"` (Vitis generates the CU clock from fixed clock 2). H chosen for G1-G4 |
| G1-G4 | **147287 / 147288 / 147289 / 147290** (relinks) | K3/K4 recipe (impx + fanout_rl) with the CU on a **generated clock**: --clock.id 2:CUs --clock.freqHz F:CUs. G1 wk 330, G2 wk 315, G3 wk2 330, G4 wk2 315 | DATA clock >300 crashes on the card (K series); a separate CU clock leaves the shell interconnect at 300. A generated clock is **not auto-scaled**, so a build only counts if its routed timing meets F (else it would be an overclock): two targets per XO | RUNNING. Expected if timing met: G1/G3 4,096 × 330 × 0.979 = 1,323.3; G2/G4 4,096 × 315 × 0.979 = 1,263.2 (wk2 eff unmeasured; K4 cu_done est. matched 0.98) vs 1,202.8. Check: a CU clock separate from clk_kernel_00 in the impl log and WNS >= 0 on it. **G1 verified 13:55** (my_rm ulp.bd): new cell `clk_wiz`, net clk_wiz_clk_out1 drives all 4 CU ap_clk + reset sync `psr_clk_wiz_clk_out1_SLR0_330mhz` + SLR0/SLR1 M01_ACLK + `hmss_0/aclk1` (HBM switch port clock, CDC inside the switch); G1 in impl since 13:53, G2-G4 in synth |
| S1-S2 | **147312 / 147313** (full builds) | **Stock DP-HLS** local affine (SWG) baseline at L=256 for the paper: course_work/dphls_stock_la (upstream kernel, TB_SCHEME=0 per-PE banks, no course cuts), slurm/build_dphls_stock.sh. S1 PE64 NB8 NK4 (32 blocks), S2 PE128 NB4 NK4 (16 blocks). HLS clock came out 300 MHz (config.sh FREQ default, not the course stock builds' 250; recorded, not re-run). Link at platform default with auto-scaling | No stock SWG 256 bp number was ever measured on the U50 (only DP-HLS's cosim ~178 GCUPS on F1, and stock LA L2048 6.7 GCUPS). Expected (GCUPS math): one stock call aligns NB pairs, phases in sequence. Compute bound per call ≈ input copy ~256 + (256/PE) strips × (256+PE−1) + traceback ≤512 + WriteTBP 512 cycles: S1 ≈ 256+1,276+512+512 ≈ 2.6k cycles → at ~150 MHz 17 µs/call → 4 CUs × 8 pairs / 17 µs = 1.9M aln/s = 122 GCUPS. Launch bound: ~118k calls/s card-wide (course PROGRESS.md) × 8 pairs = 0.94M aln/s = **~62 GCUPS** (dominates; stock NW L256 PE64 32 blocks measured 60.3). S2 (4 pairs/call): launch bound ~31 GCUPS. Both ≪ wk 1,202.8 | RUNNING (submitted 14:20); card run with the stock oracle after build |
| G1-G4 result | 147287-147290 | Generated CU clock (clk_out1_ulp_clk_wiz_0, period 3.030 / 3.175 ns confirmed in the routed timing summary; DATA_CLK stays 300). No auto-scaling for this clock. | **G1 wk 330: WNS −0.004 ns** (21 endpoints, fmax ≈ 329.6) → fails 330 by 4 ps; the clock cannot be lowered in the xclbin (fixed clk_wiz), so running it = overclocking past routed timing: NOT run without the user's OK. **G2 wk 315: WNS +0.002, met** → expected 4,096 × 315 × 0.979 = 1,263.2. **G4 wk2 315: WNS +0.021, met** → expected 1,263.2 (wk2 card efficiency unmeasured). **G3 wk2 330**: still in impl at 20:40 (7.5 h). S2 (147313, stock PE128 4×4) link FAILED; S1 (147312) built | G2, G4 card runs started 20:45 (guard 75 W / 6.25 A / 85 °C) |
| G2/G4 card | card runs 20:45-20:55 | G2 (wk, CU 315 MHz generated clock, DATA_CLK 300) and G4 (wk2, same) on the card, full protocol | Both pass all 4 exactness sets and the full 200k warm-up pass EXACT (0 mismatches, checked offline vs oracle), then **crash with a bus error after 7 / 8 passes** (firewall ep_firewall_data_c2h_00 in dmesg). cu_done estimate 1,260.3 GCUPS for both (passes at 10.4 ms) — an estimate, not a result. Peak 61.4 / 61.6 W, 50 / 56 °C: not power, not temperature. **So the data clock was not the cause**: a kernel faster than 300 MHz crashes on either clock. **New correlation (all 21 guard logs): every run with peak VCCINT ≥ 45.5 A crashed; every run ≤ 44.4 A ran, except rl hbp/impx at 43.4/44.0 (earlier firewall crashes, borderline)**. Hypothesis: a VCCINT current (or droop) limit around 44-45 A on this card. Raw: results/card/<build>/run_fail1, power_guard_fail1.csv | Test G2a: same xclbin, same 315 MHz, only 3 CUs (NKRUN=3 → ≈ 38 A expected). Clean ⇒ current, not clock |
| S1 card | (ssh node08, run/card_dphls_stock.sh) | Card run of the **S1** stock build. NB: 147312 actually built **PE64 NB4 NK6** (builds/la_stock_pe64_nb4_nk6_L256, 24 blocks = 6 CUs × 4 pairs/call, CU k on HBM[3k..3k+2]), not NB8 NK4 as the S1-S2 row says; DATA_CLK auto-scaled 300 → **132.8 MHz** (AUTO-FREQ-SCALING-04). S2 (PE128 NB4 NK6) link failed placement: 1,138,125 LUT needed > 870,720. Event-loop host course_work/host/host_la_evloop.cpp (no LONG_TILE, TYPE_FRAC_BITS 4, idx int16), --mode evloop --pin 2 --inflight 64; stock oracle course_work/tools/swg_ref.py (= ORIG tools/swg_ref.py) --pe 64 --int-bits 12 (ap_fixed<16,12>, NINF −1024), compare --ignore-score; sets mix n10000 s2, edge, affedge n1000 s4, adv n2000 s7, full n200000 s3 reps 11. Guard 75 W / 6.25 A / 85 °C | The paper's measured stock SWG 256 bp baseline | Expected: compute bound per call ≈ 256 + 4 strips × 319 + 512 + 512 ≈ 2.56k cycles at 132.8 MHz = 19.2 µs → 6 CUs × 4 pairs / 19.2 µs = 1.25M aln/s = 82 GCUPS; launch bound ~118k calls/s × 4 pairs = 0.47M aln/s = **~31 GCUPS** (expected to dominate). Either way ≪ wk 1,202.8. DONE (next row) |
| G2a | card 21:00 | G2 xclbin (wk, CU 315 MHz), **NKRUN=3**: same bitstream and clock, only CUs 1-3 driven (CU 4 idle) | **Clean: all 23 passes, every set EXACT**, tput 844.8 GCUPS = 3 × 4 × 256 × 315 MHz × 0.873 (0.873 = 0.98 × 0.889 call fill: 200k pairs over 3 CUs → 6 calls of 12,500 slots = 225k slots). Peak **VCCINT 34.3 A**, 52.4 W, 48 °C. With 4 CUs the same bitstream crashed at 47.2 A. **Confirms the limit is VCCINT current (~44-45 A), not the clock and not board power.** wk at 300 MHz peaks 43.5 A, just under it. GCUPS ceiling at wk's current per GCUPS ((43.5 − 10.3 idle) / 1,203 = 0.0276 A/GCUPS): ≈ (44.4 − 10.3) / 0.0276 ≈ 1,235 GCUPS (≈ 308 MHz). G2 at 315 on 4 CUs needs ≈ 3.7 A (≈ 3.1 W core, ≈ 10 % of dynamic) less. power_opt_design already measured no saving (M8c), not repeated. Guard now also trips on VCCINT > VINTMAX (default 45 A) | next: cut core current per cell (resets/CE off the datapath, fewer FFs per PE) on the G2 recipe |
| S1 card result | (ssh node08, 2026-12-10 20:47) | bash run/card_dphls_stock.sh la_stock_pe64_nb4_nk6_L256; results/card/la_stock_pe64_nb4_nk6_L256/ (card.log, power_guard.csv, run/*.json) | measured stock baseline | **29.23 GCUPS, exact.** full 200,000 × 256×256 pairs (s3), reps 11: kernel median 0.448371 s (spread 0.44835-0.44948) → **446,058.9 aln/s × 65,536 / 1e9 = 29.233 GCUPS** (e2e incl. BO sync 425,046.5 aln/s = 27.86). 30 s sustained phase: 445,946 aln/s (67 passes, CU finish spread 0.8 ms). **0 mismatches** vs the stock oracle (--ignore-score) on every set: full 200,000, mix 10,000, edge 23, affedge 1,000, adv 2,000; pwr-phase output byte-identical to tput. Clock: DATA_CLK **132 MHz** in the xclbin (link: achieved 132.8, requested 300). Power: 21.05 W median / 21.07 W max over the sustained window (45 guard samples), guard peak 21.2 W, 12 V 1.58 A, FPGA 45 °C; parked on vadd. Launch bound as predicted: 446k / 4 pairs = 111.5k calls/s card-wide (18.6k per CU = 53.8 µs per call vs ≈19 µs compute), vs expected ~118k calls/s / ~31 GCUPS. Our wk 1,202.8 is 41.1× this |
| G3 result | 147289 (COMPLETED, 7 h 46 min) | wk2, CU on generated 330 MHz clock, impx + fanout_rl; builds/swg_v4_wk2_pe256_nb4_nk4_L256_g330xfo | **Meets 330: routed WNS +0.008 ns on clk_out1_ulp_clk_wiz_0** (overall +0.007, WHS +0.009). xclbin built. GCUPS math: 4,096 × 330 × 0.979 ≈ 1,323 GCUPS if it ran, but the estimated VCCINT is 10.3 + 0.0276 × 1,323 ≈ 46.8 A, above the ~44.4 A clean limit (G2 crashed at ≥45.5 A), so 4 CUs are expected to crash. Not run on the card yet; 3-CU estimate ≈ 992 GCUPS (below the 1,202.8 best). |
| G2 card (4 CUs, guarded) | card 2026-12-15 23:40 IST; bash run/card_run.sh swg_v4_wk_pe256_nb4_nk4_L256_g315xfo, PMAX=75 I12MAX=6.25 TMAX=85 VINTMAX=45 | G2 (wk, CU 315 MHz) on all 4 CUs again, now with the VCCINT guard. Earlier 3-CU G2a results moved to run_nk3/, card_nk3.log, power_guard_nk3.csv | All 4 exactness sets **EXACT** (mix 720.8, adv 711.2 GCUPS on small sets). Full run: **GUARD_TRIP VCCINT 46.3 A** (27.6 A on the small sets, then 46.3 A in the first sample of the full run; 39.8 W, 45 C). No full throughput number. Same limit as the earlier crash (≥45.5 A). GCUPS math: 4,096 × 315 × 0.979 ≈ 1,263 would beat 1,202.8, but it needs ≈ 46 A against a ≈ 44.4 A ceiling. **Guard bug found:** card_remote's EXIT trap killed the guard during its 2 s sleep, so vadd was never loaded and the CUs kept running (61 W, seen by the next run). Fixed: the guard ignores TERM/HUP once tripped and card_remote waits for it. |
| G3 card (residual, invalid) | card 23:41 IST | First G3 attempt, right after G2 | Tripped at once on G2's still-running CUs (61 W, 46.9 A) before its own host compiled. Invalid; kept as card_residual.log, power_guard_residual.csv. Card parked on vadd by hand (15.4 W). |
| G3 card (4 CUs, guarded) | card 23:44 IST; bash run/card_run.sh swg_v4_wk2_pe256_nb4_nk4_L256_g330xfo, same limits, fixed guard | G3 (wk2, CU 330 MHz, routed WNS +0.008) on all 4 CUs | All 4 exactness sets **EXACT** (mix 740.2, adv 753.3 GCUPS on small sets). Full run: **GUARD_TRIP VCCINT 49.8 A** (64.4 W, 5.15 A on 12 V, 52 C). **GUARD_RELOAD succeeded** (fixed guard works; card back to 15.3 W). GCUPS math: 4,096 × 330 × 0.979 ≈ 1,323 would beat 1,202.8, but it draws 49.8 A, 5.4 A over the clean ceiling (≈11 % of dynamic core current). |
| G3u card (4 CUs, NO VCCINT guard) | card 2026-12-16 01:54 IST; PMAX=75 I12MAX=6.25 TMAX=85 **VINTMAX=1000** REPS=3, run explicitly requested by the user | G3 (wk2, CU 330 MHz on generated clock, routed WNS +0.008) on all 4 CUs, core-current check off, other guard limits on, 3 timed reps (standard is 11) | **Completed, no crash. tput EXACT (200,000 pairs, 0 mismatches, 0 drops): 1,318.2 GCUPS kernel** (kernel 10.148 / 9.943 / 9.937 ms, median 9.943), e2e 448.5 GCUPS. All 4 correctness sets EXACT. Peak VCCINT **49.3 A**, 63.5 W, 12 V 5.07 A, 46 °C. Efficiency 1,318.2 / (4,096 × 0.330) = 0.975. Parked on vadd afterwards. **Caveat:** 4.9 A above the clean ceiling; the same regime crashed G2 on 10 Dec after 7 passes at 47.2 A, so whether it is reproducible is unknown, and it ran 3 reps, not 11. card_run reported exit 143 (CARD_FAIL) only because the new EXIT trap passed on the guard's kill status; fixed in card_remote.sh. |
| G3u full (4 CUs, NO VCCINT guard, 11 reps) | card 2026-12-16; PMAX=75 I12MAX=6.25 TMAX=85 VINTMAX=1000, standard REPS=11, run explicitly requested by the user. The 3-rep run moved to run_u3/, card_u3.log, power_guard_u3.csv | Same xclbin and settings as G3u, full protocol | All 4 correctness sets EXACT, then **Bus error (core dumped) after 6 full 200k passes** (cu_done 9.9-10.4 ms ≈ 1,260-1,324 GCUPS each), so there is no tput.json. Peak VCCINT 49.6 A, 63.9 W, 49 °C. Card recovered (xclbin UUID cleared; reprogrammed to vadd, 15.4 W). **Conclusion:** 330 MHz on 4 CUs is not sustainable on this card. Both 4-CU over-limit runs that went past 6-8 full passes crashed (G2 at 47.2 A after 7, G3 at 49.6 A after 6); the 3-rep G3u finished only because it stopped at ~7 passes. Its 1,318.2 GCUPS is a peak measurement, not a reportable sustained result. Best stays wk 1,202.8. |
| G3s (4 CUs, no VCCINT guard, CU start stagger) | card 2026-12-16 02:02 IST; STAGGER=100 (new HOST_STAGGER_US: CU c starts each pass c × 100 µs late), VINTMAX=1000, REPS=11; first attempt 02:01 never ran the host (env-in-expansion bug in run_perf.sh, fixed with `env`; kept in bad_s100/) | Test whether the crash comes from the ~35 A load step when all 4 CUs start a pass together | All 4 correctness sets EXACT, then **Bus error after 7 full passes**, same firewall (ep_firewall_data_h2c, 0x100010 ERRS_RID/ERRS_BRESP), peak 49.5 A, 48 °C. **Stagger does not help.** New guard column: VCCINT voltage reads 0.852 V flat from idle to 49.5 A (0.5 s sampling, regulator sense point), so no static droop is visible. |
| G3 crash analysis | dmesg + RUNS P1b/P2/G2a | Why the bus errors happen | Each crash is the shell's **AXI firewall 5 (ep_firewall_data_h2c)** seeing corrupted AXI responses (ERRS_RID: read response with an unknown ID; ERRS_BRESP: bad write response) on the host→card-memory path. The driver resets the card, the host's mapped buffers disappear, and the host dies with SIGBUS. It also fires in kernel-only passes with no host data traffic, so the corruption starts on the card side (HBM/interconnect logic). Separator: **sustained VCCINT ≥ ~45 A**. wk 300 at 43.5 A ran 919 passes in 10 s (P2); G2a 34 A clean; every 4-CU run at 46-50 A (G2 ×2, G3u full, G3s) crashed after 6-8 full passes. hbm_aclk slack does not separate them (clean wk +0.005, G3 +0.007). Not fixable from the host (stagger tried). Fix = less core current: G3 needs ≈ 5-6 A less (12-14 % of its dynamic current), i.e. a lower-power design or fewer active PEs. |
| wk3 (walker reads one bank) csim + OOC + power | csim 148586, OOC 148587, power_report 148589 (vectorless tr 12.5 %, out/power/wk3_ooc_tr12) | First core-current cut: walker BRAM reads only the bank its packet uses instead of all 8 | CSIM_PASS (46 runs, mutants caught). OOC 378 MHz, CU LUT 103,852. Power vs wk2 OOC: dynamic **7.218 vs 7.284 W per CU (-0.9 %)**. BRAM 0.690 vs 0.734, signals 2.105 vs 2.190, but LUT logic +11k (8-way bank mux), 1.660 vs 1.594 W. Over 4 CUs that's about -0.26 W ≈ -0.3 A, against the 5-6 A G3 needs. **Not worth a chip build.** GCUPS math: no change to PEs, clock or efficiency, so it can't move 1,202.8. It only matters as current headroom, and -0.3 A buys about 11 GCUPS (0.3 / 0.0276). |
