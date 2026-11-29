# swg_v4_sp: swg_v4_nh + s'' precompute fold (one change)
Probe nosp (v4_probe, 143756) put the s' path at ~3.9k routed LUT per engine (~15 LUT/PE): match compare, the Hd
threshold t = max(-Hd - 2oe, 0), the sS / sT registers and the max one stage later.
With compile-time scoring (FIXED_SC) t <= T0 = -2oe, so per base case max(S, t) = (Hd < T0 - S) ? T0 - Hd : S, and
it is the constant S when S >= T0 (default 2/-3/-2/-1: match -> constant 8; mismatch -> Hd < 3 ? 6 - Hd : 3).
The precompute now writes s'' directly to sS; sp1 = sS; the sT registers and the max are gone.
MUT17 (no clamp) stays: s'' = S without t. csim list = v4_nh's (copy).
## Log
- csim 143816, cosim 143817, OOC NB1 143818 (vs probe base fill 25.2k), hlsdiag 143819 submitted.
- cosim 143817: COSIM_PASS (50/50).
- hlsdiag 143819 (PE64 NB1): FillTask 29.3k LUT / 25.9k FF vs v4_nh 30.3k / 26.0k (-3.4 % LUT). Routed check: OOC NB1 143818.
- csim 143816: CSIM_PASS (46 runs; the abort is the MUT1 SWG_RANGE run, as in v4_nh).
- OOC NB1 143818: FillTask 25.08k LUT (23.7k logic, 38.4k FF) vs probe base 25.24k / 38.8k FF; CU 38.6k, 390 MHz (base 391).
  => -0.6 % LUT: Vivado had already folded the constant max; the nosp probe's 3.9k is the s' use in stage 1 (3-way max
  compare / select on cz), not the precompute. NOT KEPT (neutral); main line stays v4_nh.
