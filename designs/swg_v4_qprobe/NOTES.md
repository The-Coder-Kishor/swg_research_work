# swg_v4_qprobe: OOC ablation probes of swg_v4_qr (measurement only, never built or shipped; PLAN_2TCUPS A1)
Purpose: decide which part of the 18.8k-LUT v4_qr fill to shrink first (the user's direction on 2026-12-02: smaller
traceback and smaller PEs to fit more engines). Same method as swg_v4_probe (v4_nh, 2026-11-29): route the same
source at NB 1 with one component removed; each delta vs base = routed LUT of that component.
- base: v4_qr exactly. PROBE_NOCARRY: DspTake = false (column-carry take / select trimmed; the hacc DSP stays).
  PROBE_NOTB: pointer word = 0 (deskew, store, dir / flag registers trimmed). PROBE_NOSP: s' = 0 (match compare trimmed).
- Jobs (preset v4_qprobe, out/ooc/swg_v4_qprobe_nb1_v2.6_<tag>): base 145640, nocarry 145641, notb 145642, nosp 145643
  (145636-9 failed in HLS: only src/ had been copied, params.h missing).
