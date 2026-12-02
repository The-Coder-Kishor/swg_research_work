# swg_v4_qprobe: OOC ablation probes of swg_v4_qr (measurement only, never built or shipped; PLAN_2TCUPS A1)
Purpose: decide which part of the 18.8k-LUT v4_qr fill to shrink first (the user's direction on 2026-12-02: smaller
traceback and smaller PEs to fit more engines). Same method as swg_v4_probe (v4_nh, 2026-11-29): route the same
source at NB 1 with one component removed; each delta vs base = routed LUT of that component.
- base: v4_qr exactly. PROBE_NOCARRY: DspTake = false (column-carry take / select trimmed; the hacc DSP stays).
  PROBE_NOTB: pointer word = 0 (deskew, store, dir / flag registers trimmed). PROBE_NOSP: s' = 0 (match compare trimmed).
- Jobs (preset v4_qprobe, out/ooc/swg_v4_qprobe_nb1_v2.6_<tag>): base 145640, nocarry 145641, notb 145642, nosp 145643
  (145636-9 failed in HLS: only src/ had been copied, params.h missing).

## Results (NB1, routed, per engine; FillTask = 256 PEs)
| probe | FillTask LUT | logic | SRL | FF | RAMB36 | CU LUT | OOC MHz | delta fill LUT | per PE |
|---|---|---|---|---|---|---|---|---|---|
| base | 18,492 | 16,823 | 1,669 | 32,651 | 64 | 32,069 | 386 | | 72.2 |
| nocarry | 17,919 | 16,505 | 1,414 | 22,212 | 64 | 31,401 | 398 | -573 | 2.2 |
| notb | 16,629 | 16,374 | 255 | 28,009 | 16 | 30,160 | 390 | -1,863 | 7.3 |
| nosp | 16,026 | 14,357 | 1,669 | 27,013 | 64 | 28,305 | 388 | -2,466 | 9.6 |
Walkers 1.33-1.44k each, unchanged by the probes.
- Column carry is now cheap (0.6k; the compare lives in the hacc DSP since v4_dsph) but holds 10.4k FF.
- Pointers 1.9k, of which the deskew SRLs are 1.4k. s' (match compare + its registers) 2.5k.
- **The rest is 13.6k = ~53 LUT/PE (74 % of the fill)**: cell recurrence (V / U / X / Y update, the hold-on-invalid
  muxes), query ring / staging, control. That is where a PE shrink has to come from; the three probed parts together
  are at most 4.9k (26 %).
- nohold (-DMUT=8: the left state v / x / fI takes every column, no hold-on-invalid mux): job 145683.
  Result: FillTask 18,310 LUT (base 18,492): the hold muxes cost only ~0.2k (0.7 LUT/PE); not worth a change. CU 31.9k, 388 MHz.
- noq (PROBE_NOQ: constant per-PE query, so the query rings and staging chain go; s' compare stays): job 145684.
  Result: FillTask 18,194 LUT (base 18,492): query rings + staging cost only ~0.3k LUT (1.2 LUT/PE) but 5.4k FF
  (27,249 vs 32,651). Not a LUT lever. CU 31.0k, 386 MHz.
- **Conclusion of A1:** carry 0.6k, pointers 1.9k, s' 2.5k, hold 0.2k, query 0.3k. The remaining ~13.3k (~52 LUT/PE)
  is the V/U/X/Y recurrence itself (adders, max trees, C-slow state muxes). A real PE shrink has to restructure that
  arithmetic (A5: 2 rows per PE sharing state, or narrower score fields), not trim the surroundings.
