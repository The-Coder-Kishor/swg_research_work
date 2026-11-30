# swg_v4_2r: 2-row PEs on swg_v4_qr (estimate only, NOT implemented)
Idea (PLAN lever "2-row PEs"): one PE computes rows 2p, 2p+1 of the same column in the same stream turn (SPE/2 PEs),
so per-PE overhead that does not scale with rows is shared by two rows. Rule for this step: estimate the shareable
LUTs from the v4_qr code first; implement only if the honest estimate is >= 5 % of the fill LUT.

## Baseline (v4_qr OOC NB4, out/ooc/swg_v4_qr_nb4_v2.6/util_hier.rpt, FillTask_0)
FillTask 18,660 LUT = 16,991 logic + 1,669 SRL, 32,675 FF, 128 DSP. Of the logic, ~4.2k sits in the 64 store-BRAM
wrappers (per bank, not per row); the flat FillIter body is ~12.75k logic LUT = ~50 LUT/row, 32.7k FF = ~128 FF/row.

## Per-row state / logic in FillIter and whether a 2-row PE shares it
| item (per row now) | kind | shared by 2 rows? | routed LUT saving / engine |
|---|---|---|---|
| column chain rp/tk/ep/r in m1 and m2 (10 FF) | pure shift regs, no logic | yes: one m1/m2 pair per PE | 0 LUT (-1.3k FF) |
| query staging qa/qb + rings qn0/qn1/qc0/qc1 (18 FF) and their 2:1 muxes (qb shift, qn1 = in_tok ? qa : qn0, qn = tkn ? qn0 : qc0) | data per row | no: each row holds its own base; the selects (a.psh, in_tok, tk1) are already shared signals | ~0 |
| "per-PE control": token reset vL/xL/fL = tk1 ? const : v/x/fI, bubble hold v_n = rp2 ? vo : vLm | 2:1 muxes on per-row data | no: the select would be shared, but the mux data are per row, so the LUT count is unchanged | ~0 |
| vertical cell regs ub/yb/fb between rows 2p and 2p+1 (7 FF) | regs | removed (row b reads row a combinationally) | 0 LUT (-0.9k FF) |
| carry m1/m2 regs ce/ha/ci/tv (~58 FF incl. DSP P) | regs | halves: the column advances 2 rows per turn, so 1 carry reg set per row | 0 LUT (up to -7k FF) |
| carry take muxes ce1 = take ? ~0 : r, ci1 = take ? m : ci2, DspTake, DspV | per carry update | no: every row is still one max step (a 3:1 per 2 rows costs the same as two 2:1) | ~0 |
| s' precompute (match compare), clamp t / sp1 max, stage 1 / stage 2 arithmetic | per cell | no | 0 |
| deskew SRL dly[i] (row 32g + r delayed 2 (31 - r) cycles: 4 b x ceil(D / 32) SRL32 = 1,408 / engine) | SRL | partly: skew per 32-row bank drops from 62 to 30 cycles, every line fits one SRL32 per bit | 1,408 -> 960: **~-0.45k** |
| store (per bank pw* regs, BRAM wrappers, gc/gp counters) | per bank | unchanged | 0 |
| fanout replication of shared control (ph, tk, rp) | Vivado | maybe fewer copies | ~0.1-0.3k (guess) |

**Estimate: ~0.5-0.75k LUT per engine = 2.7-4 % of the fill (1.9-2.8 % of the 26.5k engine)**, with the FF count
dropping ~25-30 % (~8-9k FF/engine), which does not help: the engine count is LUT-bound (16 engines x ~40k FF is
~37 % of the U50 FF, and OOC LUT does not change with CLB packing). The items the idea targets (valid/token/eop bits,
query staging/ring registers, carry pipeline registers) are registers without LUTs in this design; the per-row LUT
logic (cell, s', carry take, query selects) is data-wide per row and does not share.

## Costs (why the clock would drop as well)
- Cell: the per-row recurrence (left loop) stays stage 1 + stage 2 in one turn, but row 2p+1 must read row 2p's
  u'/y'/fD of the same column in the same turn. With rows a/b offset by one cycle (s2_a and s1_b in one cycle) the
  per-cycle path becomes s2 + s1 (4-bit subtracts / compares / selects twice, ~1.8-2x the current half-cell); there
  is no further register to place without returning to one row per turn (= the current design).
- Carry: today each row's carry spends one cycle in the DSP (m1 -> P = m2) and one in the take mux (m2 -> m1). At 2
  rows per turn each row gets one cycle, so DSP C->P + take mux + route to the next DSP's C would be one cycle
  (v3_dsp lost 9 % clock with a DSP in the combinational path), or the carry runs at 2 cycles/row and falls behind the
  cell wavefront by one cycle per row, needing per-row V/H delay lines (more SRL/FF than saved). The two-row DSP
  pairing also breaks: rows a/b of one column are sequential (hacc_b = hacc_a + V_a, take_b after take_a), not two
  independent SIMD lanes.

## Verdict
Honest estimate < 5 % fill LUT (~3 %) with a likely clock loss well beyond the +-5 % noise -> **stopped before
implementation** (no preset, no csim list, no jobs). The one real gain, the deskew SRL (~0.45k), comes from halving
the skew per bank, not from sharing; it is a separate, smaller lever (shorter deskew), worth ~2 % of the fill at most.
