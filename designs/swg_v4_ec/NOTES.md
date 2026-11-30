# swg_v4_ec: swg_v4_nh + relative column carry (one change)
Probe nocarry (v4_probe, 143754) put the column-carry max at ~4.6k routed LUT per engine (~18 LUT/PE): per PE an
11-bit compare hs > cm1 behind the hacc add hs = ha1 + hv, then an 11-bit select cm2 = take ? hs : cm1 (+ row index).
Change: store the carry relative to the running H, e = cm - hacc (e1[m+1] = cm1 - H(m-1, j)). Then
H(m) > cm1 <=> V > e1 <=> d = e1 - V < 0, and e2 = take ? 0 : d. The compare is the sign of one subtract that does not
wait for the hacc add (off the ha1 -> hs carry chain), and the 11-bit 2:1 select becomes an AND with !take.
Rows >= Lq: d wraps mod 2^11, so e + hacc = cm (mod 2^11) still holds and the bottom tracker rebuilds
cm2[SPE] = e2[SPE] + ha2[SPE] (one 11-bit add per engine). hacc (ha1 / ha2 / hs) stays: D0n needs absolute H.
MUT20 (non-strict: d <= 0), MUT21 (rows not masked) and m == 0 (always takes) keep their semantics.
Also the enabler for swg_v4_dsph (hs and d are both "x + V": packable into DSP48E2 SIMD lanes).
csim list = v4_nh's (copy).
## Log
- csim 143876: **CSIM_PASS (46 runs)**, every mutant caught (MUT17 332, MUT20 210, MUT21 88 mismatches; the abort is the
  MUT1 SWG_RANGE run, as in v4_nh). cosim 143877: **COSIM_PASS** (50/50).
- OOC NB1 143878 (vs probe base = v4_nh NB1): FillTask **24,450 LUT** (23,044 logic + 1,406 SRL, 38.6k FF) vs 25,237
  (-787, -3.1 %); CU **37,989** vs 39,078 (-2.8 %); WNS +0.091 -> **399 MHz** (base 391); 0 DSP.
  summary: ~11 engines, chip ~259 MHz, **projected 703 GCUPS** (base 689). Worst path now WalkTask (w_len -> 5 LUT
  levels), not the fill; FillTask worst +0.111 (query staging in_tok -> qn0). Verdict: **KEEP** (small but free).
- OOC NB4 143977: **31.9k LUT/engine** (v4_nh 33.1k, -3.6 %), 357 MHz (v4_nh 358) -> ~744 GCUPS (projection floors to 13
  engines either way). Worst: FillTask p_vld -> a_more -0.193, WalkTask q_c -0.106. Kept as the LUT base for v4_dsph.
