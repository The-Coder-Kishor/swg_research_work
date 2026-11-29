# swg_v4_probe: OOC ablation probes of swg_v4_nh (measurement only, never built or shipped)
Purpose: HLS LUT estimates are ~3.2x the routed fill LUT and only good for ratios. To pick the next PLAN lever with
real numbers, the same v4_nh source is routed at NB 1 with one component removed (default build = v4_nh exactly):
- base (no flag); PROBE_NOCARRY (column-carry compare / select gone; hacc kept for Hd); PROBE_NOTB (pointer = 0:
  deskew, store words, dir / flag registers trimmed); PROBE_NOSP (s' = 0: match compare, Hd threshold, max trimmed).
Each delta vs base = routed LUT of that component. Preset v4_probe (NB1), out/ooc/swg_v4_probe_nb1_v2.6_<tag>.
Jobs: base 143753, nocarry 143754, notb 143755, nosp 143756. slurm/ooc.sh got an optional OOC_TAG suffix.
- probe base (143753, = v4_nh at NB1): CU 39.1k LUT, 391 MHz. FillTask 25.2k LUT (23.8k logic + 1.4k SRL) = ~98 LUT/PE (v3_cs 44.0k, v3_hacc 40.1k). Walkers 1.4k x2, AxiW 1.2k, Gather 0.8k, LoaderR 0.6k.
- nocarry (143754): FillTask 20.7k LUT (19.2k logic), CU 34.1k, 396 MHz. => column-carry max compare/select = ~4.6k routed LUT (~18 LUT/PE, 18 % of the fill).
- nosp (143756): FillTask 21.3k LUT (20.2k logic, SRL 1.05k), CU 33.5k, 403 MHz. => s' path (match compare, Hd threshold t, max, sS/sT/sp1 regs) = ~3.9k routed LUT (~15 LUT/PE).
- notb (143755): FillTask 22.5k LUT (22.5k logic, 0 SRL, B36 64->16), CU 36.1k, 364 MHz. => pointer path (deskew SRL 1.4k + store/dir logic 1.3k) = ~2.7k (~10.5 LUT/PE).
- Summary of the 25.2k routed fill (v4_nh, per engine): column-carry max ~4.6k (18 %), s' path ~3.9k (15 %), pointers ~2.7k (11 %), rest (cell recurrence stage 1/2, staging, control) ~14k (~55 LUT/PE, 56 %).
