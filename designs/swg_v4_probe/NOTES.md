# swg_v4_probe: OOC ablation probes of swg_v4_nh (measurement only, never built or shipped)
Purpose: HLS LUT estimates are ~3.2x the routed fill LUT and only good for ratios. To pick the next PLAN lever with
real numbers, the same v4_nh source is routed at NB 1 with one component removed (default build = v4_nh exactly):
- base (no flag); PROBE_NOCARRY (column-carry compare / select gone; hacc kept for Hd); PROBE_NOTB (pointer = 0:
  deskew, store words, dir / flag registers trimmed); PROBE_NOSP (s' = 0: match compare, Hd threshold, max trimmed).
Each delta vs base = routed LUT of that component. Preset v4_probe (NB1), out/ooc/swg_v4_probe_nb1_v2.6_<tag>.
Jobs: base 143753, nocarry 143754, notb 143755, nosp 143756. slurm/ooc.sh got an optional OOC_TAG suffix.
