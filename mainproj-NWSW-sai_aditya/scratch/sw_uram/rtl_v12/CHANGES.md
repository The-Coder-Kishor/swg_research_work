# rtl_v10: relay and register-tree version of the 317 MHz design

Base: the 100-array build that closed at 317 MHz (checkpoint `~/uram/sw5/out/a100_f333_v5`).
Its sources are `sw_uram/rtl/*` with `sw_pe.v` replaced by `sw_uram/rtl_v1/sw_pe_v5.v`
(md5 2ce710a1, identical to RCE `~/uram/sw5b/rtl/sw_pe.v`). `sw_uram/rtl/sw_pe.v` in git is the
slower parallel-clamp PE and is NOT the build source. This directory starts from that exact base.

**No PE logic changed. `sw_pe.v`, `sw_array.v`, `sw_axis.v`, `sw_kernel.v` are byte-identical to the base.**

## Why (measured on the 333 MHz routed checkpoint, read-only analysis)

5,666 endpoints have slack below +0.146 ns (would fail at 350 MHz). Outside the PE loop:

| Class | Endpoints | What it is | Net delay | Distance |
|---|---|---|---|---|
| B  unit result enable | 1,353 | op_valid -> en_rep -> opbuf CE | 2.5 ns | ~123 slices |
| C  mclr | 324 | one reg -> a_max/h_max R pins of 25 PEs | 2.6 ns | fanout 500 |
| D  group capture | 1,205 | go/sel/cap/selr fan-out into the 64-bit segments | 2.5 ns | ~125 slices |
| E  cap2 and output | 195 | group result -> cap2 mux, cap2 -> output FIFO | 2.5 ns | ~126 slices |
| lack | 46 | group lack -> unit nops R pin | | |

All have 0-2 logic levels, so they are wire problems that registers (relays, fan-out trees) fix.

## What changed

### sw_unit.v (classes B)
* `a_op_valid`/`a_op_data` pass through `RLY` (default 3) single-copy relay registers
  (`shreg_extract=no`, `dont_touch`, so they stay separate flip-flops and can be placed along the route),
  then `en_mid` (one per 64-bit segment), then one enable copy per sub-block of 16 flip-flops
  (`REPS` = 4 per segment; was one enable per 64 flip-flops).
  Latency from `a_op_valid` to the shift enable: `LAT = RLY + 2` (was 1).
* Result side waits `DN = LAT - 1` extra cycles so a result is announced only after its last op has
  shifted in: `a_done` goes through a `DN`-stage delay (`dd`); `rv` is set from the delayed pulse.
  `hp` (a single register) keeps `hold` asserted between `a_done` and `rv`, so the array cannot start the
  next traceback in that gap. `hold = rv | a_done | hp` has the same logic depth as before.
  `rtag`/`trp` still update on `a_done` (unchanged timing).
* `nops` counts on its own enable register (`en_cnt`) at the same latency as the shift enables.

### nw_wcap.v (classes D, E)
* Control path is a 3-tier fan-out tree (4 copies -> 1 per 64-bit segment -> 1 per 16-bit sub-block)
  for both `go` (capture enable) and `sel` (source select). No control register drives more than ~16 loads.
* `OREL` output relay registers on `dat`; `done` is delayed by the same number of cycles, so `done` still
  rises in the cycle in which `dat` holds the captured data. Latency go -> done is `3 + 1 + OREL`
  (was 2).

### sw_top.v
* Group capture: `OREL = GREL = 2` (group result -> cap2 mux gets two relay stages). cap2: `OREL = OREL2 = 1`.
* `res_ack` into each unit goes through `RA = 2` relay registers.
  `ackp[i]` in the group FSM is set when unit i is acknowledged and cleared when its `rv` is seen low;
  a capture from unit i cannot start while `ackp[i]` is set. This makes the delayed acknowledge safe
  by protocol rather than by timing margin.
* Group FSM, `gtake`, `gv`, credits and the top-level pointer logic are unchanged. They only see
  `done` later, and they are latency-insensitive: `busy`/`busy2` serialise captures, a group result
  (`gv`) is held until cap2 has captured it (`gtake` follows cap2's `done`), and `r_ready` has
  4 spare FIFO entries for the one capture in flight.

### sw_chain.v (class C)
* `mclr` reaches the PEs through `mclr_a` (4 copies) then one `mclr_p` per PE (20 loads each).
  The clear lands 2 cycles later than before. It is still before the earliest possible update:
  with `do_start` at cycle t, the old clear is applied at the end of t+1, the new one at the end of t+3,
  and PE 0 cannot update h_max/a_max before the end of t+5 (in_valid t+2, in_valid_r t+3, vl_o t+4, vl2 t+5).

## Not changed (known remaining items)
* `sw_axis.v`: the 1,023-bit output FIFO is LUTRAM whose write enable is `r_valid` with fanout ~1,190
  (about 80 endpoints, slack +0.006 .. +0.142 at 333 MHz). Not touched here: `sw_axis` is not covered by
  `tb_sw_top`. Next step if it shows up in the next timing report.
* PE-loop paths (classes A1/A2/A3, 2,509 endpoints): untouched by design; they depend on placement.
* dispatch chain / credits (class F, 77 endpoints, mostly positive).

## Verification (all on RCE, Vivado 2025.1 xsim; control = same base with the original relay-free RTL, `~/uram/rtl_ctrl`)

Self-checking testbench `tb_sw_top.v` (golden score, end position, op count and every op for each pair). Vector sets: v_small, v_edge128, v_mix, v_200 (`sw_uram/test`).

| Run set | Control | rtl_v10 |
|---|---|---|
| NA=4 (1 group), 4 vector sets + 2 with 25% output stall | 6/6 PASS | 6/6 PASS |
| NA=20 (3 groups, exercises group mux and cap2 mux), same | 6/6 PASS | 6/6 PASS |
| Heavy output stall (r_ready high ~19% of cycles; low 7,685-34,047 cycles per run), NA=4 and NA=20, 3 vector sets | 6/6 PASS | 6/6 PASS |

Cycle cost of rtl_v10 (same vectors, plain runs): +15 to +39 cycles per run (0.1% to 0.4%); at NA=20 the 79% utilisation case is 9417 vs 9432 cycles.

Synthesis check (out of context, NA=16, `synth_top.tcl`): all relay and tier registers are FDRE flip-flops (no SRL extraction, no merging);
LUTs 51,346 -> 51,403 (+57), registers 68,902 -> 76,360 (+7,458, +10.8%; 5,085 of them are output relay stages), URAM unchanged (32).
At 100 arrays expect roughly +46,000 registers (about 2.7% of the device).

Not verified: timing. No place-and-route was run; whether these relays close the class B-E endpoints at 350 MHz is only known after a build or a checkpoint experiment.
The 25%-stall runs have no banner proving the mode was on; the heavy-stall runs do (banner and `r_ready low` counts in the logs).
`sw_axis.v` and the real AXI path are not covered by `tb_sw_top`.
