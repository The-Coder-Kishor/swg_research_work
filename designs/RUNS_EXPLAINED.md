# What each experiment changes and why it should help

Companion to RUNS.md (job ids and results). Thread letters match RUNS.md.

## Background: what one engine does
- **Fill:** 256 PEs in a systolic chain compute one anti-diagonal of the 256×256 Smith-Waterman-Gotoh matrix per
  turn. Two alignments are interleaved cycle by cycle (2-way C-slow: "stream 0" and "stream 1"). Every cycle each PE
  produces a 4-bit traceback pointer.
- **Pointer store:** the pointers go into 8 BRAM banks (32 PE rows per bank) × 2 sets (double buffer: one set is
  written by the fill while the walkers read the other) = 64 RAMB36 per engine.
- **Walkers:** two traceback walkers, one per stream, request windows of pointers. The fill reads the store and sends
  each window as a packet over a small FIFO ("words", depth 8). The walker then steps up / left / diagonally to
  reconstruct the alignment.
- **Clock:** Vitis builds for 300 MHz. If any path fails, it lowers the kernel clock to the fastest the worst path
  allows (auto-scaling). So **the single worst path on the chip sets GCUPS**. The chip ran at 237.3 MHz (v4_qr) and
  now 262.6 MHz (v4_qc). The OOC run (one CU alone) is faster because nothing is far away there.

## A. Credit-based words FIFO (v4_qc). KEPT: 237.3 → 262.6 MHz, 944.6 → 1,043.8 GCUPS
**Before:** each cycle the fill decided whether it could read the store and push a packet. It needed the FIFO to
have room, so it read the FIFO's `full_n` flag. That flag fed the read-issue decision and, through it, the fill's
column / request counters (high-fanout control inside the fill).
**Problem:** the words FIFO sits between the fill and the walker. On the full chip, with 16 engines spread out
because BRAM is 99 % used, the FIFO, the walker and the fill control were far apart. The path FIFO pointer →
`full_n` → long route → fill counter was the worst path on the chip (−0.881 ns at 300 MHz). OOC never showed it,
because one CU on an empty chip is placed compactly.
**Change:** the fill keeps its own count of free FIFO slots ("credits", `cr`, 8 at power-on = the FIFO depth). It
issues a read only if `cr > 0` and decrements on issue. Each time a walker pops a packet it sends a 1-bit token back
on a separate small FIFO (`crd`), and the fill adds it back. Stale packets (from an abandoned window) are still
popped, and still return their credit, so credits never leak.
**Why it's correct:** `cr` is never larger than the real free space, so the FIFO can't overflow (csim aborts if it
ever does). The fill may wait a few cycles longer for a returned credit, but the walkers rarely let the FIFO fill,
so throughput is unchanged.
**Why it's faster:** the issue decision now depends only on a local 4-bit register next to the fill logic. The
long route is gone from the critical path. Vivado's next worst path was much less negative, so the auto-scaled clock
rose by 10.7 %, and GCUPS rose by the same ratio (10.5 % measured). Cost: +0.7k LUT/engine for the token FIFOs and
counters.

## B. Implementation settings only (relinks of the same compiled kernel)
Same netlist, so exactness can't change; only Vivado's physical choices differ.
- **AggressiveExplore physical optimisation** (after placement): Vivado tries more ways to fix slow paths. It
  duplicates high-fanout drivers so each copy drives a local subset, moves registers across LUTs (retiming), and
  rewires LUT inputs so the critical signal takes the faster pin.
- **AggressiveExplore routing:** more rip-up-and-reroute iterations on critical nets, preferring faster (longer
  span) wires for them.
- **Post-route physical optimisation:** normally off. After routing, the real wire delays are known, so a final pass
  can replicate or rewire exactly the paths that turned out slow.
- **ExtraNetDelay_high placement (pend):** the placer pretends long nets are slower than they are, so it pulls
  connected logic closer together, at the cost of more local congestion.
- **How this maps to GCUPS:** auto-scaling sets clock ≈ 1 / (3.333 ns − WNS). Every 0.1 ns of WNS recovered is
  about +2.5 % clock. Result so far: pend reached ~242 MHz on v4_qr (+2 %); impx is still running.

## C. Tighter HLS clock target (350 / 400 MHz instead of 300)
HLS splits each loop iteration's operations into pipeline stages using its own delay estimates and the target
clock. A tighter target makes it put fewer operations per stage, with registers in between. That gives shorter
combinational paths and a higher Fmax, at the cost of more flip-flops (and some LUTs for extra muxing). Our loops
keep II = 1 (one cell per PE per cycle), so the extra stages add latency, not lost throughput.
**Limit:** paths inside a loop-carried recurrence (state that must be ready the next cycle, such as the C-slow cell
state) can't be split. Only the feed-forward parts gain. The OOC runs measure how much of the critical path is
splittable.

## D. Narrower walker windows (v4_nw). Mainly LUTs (lever E), some clock
**Before:** a packet carried 2 banks = 64 rows × 4 bits = 256 bits. The walker kept 3 such windows (768 bits of
registers) and a 64-to-1 shifter to align its current row.
**Observation:** a walker only moves up (row − 1), left (column − 1) or diagonally. Rows below its position are
never needed again.
**Change:** a packet carries only the bank that contains the current row, from the row up to the bank's top:
32 rows × 4 b = 128 bits. In steady state the walker re-requests every 32 up-moves (v4_qr did every 31). Only the
first window of a walk can be shorter, which adds at most about one request per walk. Cycle model: +0.02-0.04 %
rounds, i.e. no measurable throughput loss.
**Why it saves area:** the FIFO's ~650-LUT read/output mux is per bit, so it halves. The walker's window registers
drop 768 → 384 bits, its shifter becomes 32-to-1, and the fill no longer needs the `bk[g−1]` / `bk[g]` mux to build
2-bank packets. Expected −0.6 to −1k LUT per engine (~3 % of 27k). Engines are BRAM-capped at 16 today, so the
immediate benefit is a smaller, easier-to-place walker; the LUT saving pays off later, once the store also shrinks.

## E. `in_tok` fan-out split (v4_it). Clock
**What in_tok does:** while one alignment computes, the next query is shifted in along a staging chain (`qa` / `qb`).
At the token (a new pair starts on that stream), every PE loads its next query base: `qn1[i] = in_tok ? qa[i] :
qn0[i]`, a 2:1 mux on 3 bits in 255 PEs (~765 select pins) driven by **one** register. That net spans the whole engine
(256 PEs over several clock regions). It was the most heavily routed net on the chip (~4,000-4,500 routing PIPs),
and high-fanout long nets cost ~1+ ns.
**Change:** 8 registers `qe[g]`, one per group of 32 PEs, set the cycle before. The load moves to the next ring step
(`qn0 ← qb` one cycle later). This is cycle-for-cycle equivalent: the staging chain can't shift on a token turn,
because a shift needs `!qfull` and the token needs `qfull`.
**Keeping copies apart:** identical registers are merged by HLS and Vivado. So each `qe[g]` also ORs in
`tk1[32g+31]` (the token passing the group's last PE). That makes each copy a different function, and the extra load
it causes is harmless (every PE in the group has already read its value).
**Why it's faster:** each copy drives ~96 loads and can sit next to its group, so 8 short local nets replace one long
global net.

## F. Walker phase fan-out (v4_wp). Clock
**What phase does:** each walker has a 2-bit `phase` (idle / request / step). In the HLS code, all step updates sat
inside `if (phase == 2)`, so HLS ANDed `phase` into the enable or select of every register the step writes: three
256-bit windows (768 bits), the 64-bit path accumulator, and the row / column / state registers. That's ~1,000 loads
on one net (fanout 1,007 on the chip, the largest kernel net).
**Change:** the next window and accumulator values are computed every cycle into locals that default to "hold".
Only a few 1-bit flags (`up`, `left`, `got`, `nclr`) depend on phase, and the wide registers take their enables from
those flags. All stream reads/writes stay inside the original exclusive branches, so behaviour is bit- and
cycle-identical (csim + cosim pass).
**Why it might be faster:** phase now drives a handful of flag gates; the wide fan-out moves to registered flags.
**Risk:** the decode in front of those flags got deeper (HLS estimate 6.24 ns vs 5.09), and a second large net
(`w_r` step decode, ~781 loads) is unchanged. OOC shows the net effect.

## G. Store-phase split (v4_pw). Clock
**What pws does:** every cycle the fill writes the current stream's pointers into one of the two store sets.
Per bank g: write-enable(set 0) = `pwv[g] & !pws[g]`, write-enable(set 1) = `pwv[g] & pws[g]`, where `pws` follows
the stream phase `s2` (toggles every cycle). The code already had 8 copies `pws[g]`, meant to keep each bank's enable
local.
**Problem:** all copies were assigned the same value, so HLS merged them into **one** register. It drove the write
enables of all 16 memories (64 BRAMs) spread across the die, and BRAM write-enable pins have large setup times. The
worst OOC paths of v4_qr and v4_qc start at this register.
**Change:** `pws[g] = s2 | !rp2[top_g]`. When the bank's column is valid (`rp2` true, which is exactly when
`pwv[g]` is set and the value is used), it equals `s2`. Otherwise it's never read. Each copy depends on its own
group's `rp2`, so the 8 copies are different functions and survive (confirmed in the RTL: 8 registers).
**Why it's faster:** 8 local nets of 2 loads each instead of one register feeding 16 enables across the die.

## H. Hard-block placement, RapidLayout method (tools/hbp). Clock
**Problem:** BRAM and DSP sites sit in fixed columns. With BRAM 99 % used, Vivado's placer puts an engine's 64 store
BRAMs wherever there are free sites: RapidWright found single engines spread over 7-13 clock regions. The engine's
LUTs and FFs then stretch to reach them. Every engine-wide signal (store writes, `in_tok`, `pws`, the FIFOs) becomes
a long net. This is why the chip runs at only 0.64-0.73 of the OOC clock.
**Change (RapidLayout idea: place hard blocks first):**
1. Per die, the free RAMB36 sites are split among the engines by recursive balanced bisection. Cut along the longer
   side; engines sorted by where Vivado had them, so each CU's 4 engines and neighbouring engines stay together;
   exactly 64 sites per engine.
2. DSP sites follow the same cuts. Each engine takes the 128 DSPs nearest its BRAM region.
3. Inside an engine, an optimal assignment (Hungarian algorithm) maps each block from its old relative position
   (normalised to the engine's old bounding box) to the new region. This keeps Vivado's internal arrangement (which
   bank sits beside which PE group), just compacted, so no wires cross needlessly.
4. These sites are fixed (`place_cell` + `IS_LOC_FIXED`), and Vivado places all remaining logic around them.

**Why it should be faster:** an engine's logic fills the gaps between its own hard blocks, so all its nets are short.
On the OOC CU, three of four engines shrank from 9-11 to 5-6 clock regions (one went 7 → 8).
**Risks:** a forced compact region can raise local LUT congestion, and engines may end up further from their CU's
memory interfaces. The A/B runs (same netlist, same settings, with vs without) measure the net effect.

## I. DREAMPlaceFPGA. Clock
An analytical placer. It models total wirelength as a smooth function and cell overlap as an "electrostatic" density
penalty, then minimises both together with gradient descent (GPU-accelerated). Legalisation and detailed placement
follow, handling LUT / FF / DSP / BRAM sites. Flow: our checkpoint → RapidWright (FPGA Interchange format) →
DREAMPlaceFPGA → placement back through RapidWright → Vivado routes and times it.
**Why it could help:** it optimises the whole CU's placement globally instead of incrementally.
**Caveats:** it is primarily wirelength-driven, not timing-driven, and its UltraScale+ support is preliminary. Its
value is decided by the A/B WNS against Vivado's own placement of the same netlist.
