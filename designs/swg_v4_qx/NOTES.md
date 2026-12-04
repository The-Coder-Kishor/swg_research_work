# swg_v4_qx: v4_qc + v4_nw + v4_wp + v4_pw (all OOC winners combined)
v4_nw 383 MHz (-10.6 % LUT), v4_wp 378 MHz, v4_pw 376 MHz in OOC vs v4_qr 362-372 (v4_it 360 and the HLS clock
targets were not winners). Applied the three v4_qr -> v4_x diffs to v4_qc. v4_nw and v4_pw applied by patch; two
v4_wp hunks conflicted only on context lines changed by v4_nw (the window restart `w.nv = 0` and the `up` / `left` /
`nvc` / `got` / `ain` declarations) and were applied by hand with the same edit. csim list copied from v4_qc.
- Why combine: wp and pw are inside OOC noise alone; each targets a different chip net (w_phase fan-out 1,007, the
  merged pws register driving all 64 store BRAM enables), so on chip they can add up. v4_qn is the control.
- csim 146022, cosim 146023, OOC 146024 (out/ooc/swg_v4_qx_nb4_v2.6). Chip build 146026 (afterok csim + cosim,
  SAVE_DCP=1) -> run/build_rw_card.sh (logs/pipe_swg_v4_qx.log) -> RapidWright -> card.
- csim **CSIM_PASS (46 runs)**, mutants caught; cosim **COSIM_PASS** (PE64 mix n50). Chip build running.
- OOC 146024: CU 95.6k LUT = 23.91k/engine, **359 MHz** (v4_qn 379): wp + pw add nothing in OOC (noise ~3 %; chip build 146026 decides).

## Chip + card (2026-12-04): NEW BEST
- Chip build 146026: auto-scaled to **273.3 MHz** (+4.1 % over v4_qc 262.6).
- Card (pipe_swg_v4_qx.log, results/card/swg_v4_qx_pe256_nb4_nk4_L256/): tput **1,082.8 GCUPS EXACT** (+3.7 %);
  correct_mix / adv / edge / affedge all EXACT; end-to-end step completed, no firewall trip.
- OOC had qx (359) below qn (379), but on the chip qx wins by 21.7 MHz: the walker-phase (F) and per-bank pws (G)
  fan-out splits pay off only once engines are spread over many clock regions, as predicted.
- Next: relink qx with the impx / AltSpreadLogic_high settings.
- Relinks of the same XO (2026-12-04): 146109 `_alts` (AltSpreadLogic_high placer + impx settings) and 146110 `_impx`
  (impx settings only). Mechanism: same netlist, only Vivado's physical choices change; the OOC sweep gave
  AltSpreadLogic_high +2 %, and impx gave v4_qc +3.2 % on the chip (but that build tripped the firewall, so every card
  run of these is checked for a trip).
- Hard-block placement (thread H) on v4_qx, 2026-12-04: hbp relink of v4_qc reached 292.7 MHz on the chip, so the same
  flow runs on v4_qx: export 146118 of the qx routed DCP → tools/hbp_place.py → v++ relink of the qx XO with the
  fixed RAMB/DSP sites + impx settings (swg_v4_qx_pe256_nb4_nk4_L256_hbp) → card. Bench arms skipped (HBP_BENCH=0).
- Relink results: 146109 `_alts` **279.8 MHz**, 146110 `_impx` 274.2 MHz (hbm_aclk 450 in both). Card runs failed at
  xclbin load: the U50 is down after a critical temperature/power event (tools/hbp/NOTES.md); rerun when it is back,
  with power logging.
- **hbp relink 146119 (hard-block placement + impx settings): kernel closes at the full 300 MHz** (WNS −0.010 ns,
  no auto-scaling; hbm_aclk +0.037). Estimated ~1,194 GCUPS (+10 % over 1,082.8). The slurm job ended "FAILED"
  only because slurm/build.sh greps the auto-scaling warning, which is absent when timing is met (fixed); bundle
  dist/swg_v4_qx_pe256_nb4_nk4_L256_hbp.tar.gz made by hand with the same steps. Card run waits for the vadd
  board check; it will be run with power/temperature logging (the 292.7 MHz v4_qc hbp build hit the card's
  power/thermal protection).
- hbp build card run at a capped 250 MHz (clock lowered in the xclbin): EXACT, tput 1,005.1 GCUPS. Draws +5 W over
  plain v4_qx at the same clock, so under the U50 slot-power limit it cannot beat v4_qx's 1,082.8
  (designs/CARD_FAILURE.md).
