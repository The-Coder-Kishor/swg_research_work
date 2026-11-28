# SWG-short 3: free-running fill + walker (clock push on dphls_swg_short)

Started 2026-11-19 (successor agent). Base: `dphls_swg_short` (read-only; chip 129553 = its 10-engine build).
Tree: `dphls_swg_short3/` (working), frozen snapshots `dphls_swg_short3_s1/` (step 1 only) and `dphls_swg_short3_s2/`
(steps 1 + 2; identical to `dphls_swg_short3/` at the time of writing). Only `src/short_top.cpp` and
`tb/tb_local_affine.cpp` differ from the base.

Scripts (copies of notes/swg_short/*, default TREE=dphls_swg_short3, every log names its tree):
`csim_swgs.sh`, `csim_all.sh` (+ `csim_list.txt` step 1, `csim_list_w2.txt` step 2), `cosim_swgs.sh` (TAGX, CLK),
`hls_swgs_tree.sh` (keeps all Verilog), `ooc_cu.sh` (+ `VCLK` = Vivado clock via `config_export -vivado_clock`,
+ per-process `proc_worst_*.rpt`), `swgs3_card.sh` (new card campaign, see below). Jobs: `jobs.txt`.

## Step 1: free-running fill (FillProc -> FillTask, hls::task)
- **Form.** The probe's ap_ctrl_none top does not transfer into a per-call dataflow region, so the fill is an
  `hls::task` (`hls_thread_local`, channels `hls_thread_local`) with power-on control reset and an endless
  `for (;;)` II-1 loop over the unchanged FillIter datapath. `hls_task.h` is included under `__SYNTHESIS__` only
  (csim keeps the round-robin stepper).
- **Per-call command.** `scmd_t {n, k}` (pairs per engine, scoring) written by LoaderR (loop `LdCmd`, one per engine,
  FIFO depth 2). The fill reads it only while idle (`!alive`, all pairs of the previous call done, so the array holds
  only invalid columns) and re-arms the narrow control: n, k, ninj, ndone, more, ic/dc, sel, gpc = 3, read requests.
  The query staging (q_ch, qcnt, qleft, qw) is NOT re-armed: it is synchronised by its own counters and may start on
  the next call's first query before the command is read. The per-PE datapath is under no call condition.
- **k** is now a register loaded from the command (the probe's gnC "k registered once"), not a function argument.
- **Jobs write** `write_nb` into a pending register retried every cycle (lossless). The credit (<= 2 outstanding pairs
  per set) keeps the depth-2 jobs FIFO from ever being full, so a failure is a never-expected event.
- **Drop flag.** Sticky (power-on reset only), set when a jobs `write_nb` fails; carried by every later job -> walker
  last record -> Gather -> **tb_i bit 15** (host prints a negative tb_i -> the pair mismatches). Host binary unchanged.
  The words `write_nb` is NOT counted: it is the designed lossless flow control (the request counter only advances on
  success) and fails routinely when the walker's FIFO is full. Nothing in the integrated fill can drop data.
- **csim lifetime.** FillSt is powered on once; at every call arm the don't-care registers (and k before loading) are
  poisoned. Jobs depth 2 emulated. tb counts tb_i < 0 -> `SWGS_DROP` (exit 4; csim_swgs.sh flags).
- **RTL check** (PE128 csynth, hls/t128_nb1/verilog): FillLoop II 1 depth 3, `ap_block_pp0_stage0*` constant 0, no
  `flow_control_loop_pipe` (as the probe gn32). FIFO depths in RTL: words w259_d8, jobs w16_d2, done w1_d4, req
  w19_d2, outs w90_d32, cmds w67_d2, qws / rws w128_d8, metas w20_d4.

### Gate 1 csim (csimk/s3_*, csim_list.txt) — PASS
30 exact runs (same list as the base's inl_* list + multi-call NB2 mix 333 KB 3 (short last call), adv 301 KB 4 @e,
bubbles NB2 adv KB 3): 0 mismatches, 0 flags. Mutants all caught: MUT1 523, 2 221, 3 277, 4 434, 5 646, 6 965,
7 3, 8 1000, 9 462, 10 547, 11 405. **Flag positive control MUT12** (csim: first write attempt of every job fails):
200/200 pairs flagged (tb_i < 0, SWGS_DROP, run fails), paths and max cells exact after unmasking bit 15 (retry is
lossless).

### Gate 1 cosim (cosim/*_s1.txt; real FIFO depths, multi-call) — PASS
| run | calls | csim / cosim mismatches | RTL interval per call avg (base) |
|---|---|---|---|
| NB1 mix 64 s11 KB 4 | 16 | 0 / 0 | 2,205 (2,204) |
| NB1 adv 48 s7 KB 5 (long paths) | 10 | 0 / 0 | 2,405 (2,404) |
| NB1 full 64 s3 KB 9 | 8 | 0 / 0 | 3,626 (3,625) |
| NB1 mix 48 s13 KB 3 @2/-3/-2/-2 (short last call) | 16 | 0 / 0 | 2,007 (2,006) |
| NB2 mix 64 s12 KB 2 | 16 | 0 / 0 | latency 1,800 (1,800), interval 1,829 |
| NB2 adv 50 s7 KB 3 | 9 | 0 / 0 | 1,995 (base adv 48 KB 3: 2,013) |
Drop flag 0 in every run (a set bit would show as a tb_i mismatch). Cost: +1 cycle per call (the command); bubbles
cost nothing measurable (the base already took the same column bubbles).

## Step 2: walker v2 (WalkProc -> WalkTask, hls::task)
Chip limiter was `ap_enable_reg_pp0_iter2 -> w_r` / `w_alive -> W0 CE`, 10 levels incl. MUXF7/F8 (64:1 window read).
- **Aligned window columns:** a packet (rows lo..lo+63) is stored shifted left by 4 (63 - rr), so the current pointer is
  always the top nibble of A0 (no read mux). A move up shifts all buffered columns by 4; a move left pops
  A0 <- A1 <- A2 (3 buffered columns keep runs of left moves at 1 step per cycle).
- **No FIFO-data -> decode path:** a packet lands in a register (aligned by the registered rr, +4 if this cycle's step
  moves up); the step uses registered columns only (1 cycle later than before per packet).
- **Free-running, call-agnostic task:** no n, no alive, no loop exit; serves jobs as they come; the epoch never resets.
  out / done written with write_nb only when not full (the step waits otherwise).
- Mutants: MUT7 redefined as "epoch restarts per job"; new **MUT13** alignment ignores the same-cycle move up.
- HLS (hls/s2_pe256_nb2): every loop II 1, no 200-880/885; walker ap_block constant 0, no flow control; WalkTask est.
  5.09 ns (base WalkLoop est. 6.41), FillTask est. 5.06 ns (-1.73; base -1.61). LUT est. FillTask 135.8k, WalkTask 2.9k.

### Gate 2 csim (csimk/w2_*, csim_list_w2.txt) — PASS
Same 30 exact runs: 0 mismatches, 0 flags. Mutants: MUT1 523, 2 221, 3 277, 4 430, 5 683, 6 959, 7 362, 8 1000,
9 462, 10 547, 11 405, 13 821 (adv) / 1000 (full @e); MUT12 flag 200/200.

### Gate 2 cosim (cosim/*_s2.txt) — PASS
Same 6 configs, all csim 0 / cosim 0, Verilog Pass. Interval per call avg: NB1 mix 2,208 (step 1: 2,205), adv 2,408
(2,405), full 3,631 (3,626), mix @e 2,012 (2,007); NB2 mix 1,835 (1,829; latency 1,806 vs 1,800), NB2 adv 2,000
(1,995). The walker's extra cycle per packet costs <= 0.3 % per call.

## Step 3: one-CU OOC (NB2, HLS 3.333 ns, Vivado 2.6 ns) — pending
`s2_nb2_v26` (129732, steps 1+2) and control `base_nb2_v26` (129733, dphls_swg_short unchanged, same flow).

## Step 3 result: one NB2 CU OOC (ooc/<tag>/; HLS 3.333 ns as the chip's FREQ 300, Vivado clock 2.6 ns)
| run | tree | WNS @2.6 | ≈ Fmax | LUT / FF / B36-eq | worst path |
|---|---|---|---|---|---|
| **s2_nb2_v26** (129732) | dphls_swg_short3_s2 (steps 1+2) | −0.648 | **308 MHz** (3.248 ns) | 125.2k / 91.4k / 162 | FillTask: `ap_enable_reg_pp0_iter2_rep` → zr/H → D0 → yU → fD, 10 levels, 3.23 ns, 65 % route |
| base_nb2_v26 (129733, control) | dphls_swg_short (unchanged) | −1.268 | 259 MHz (3.868) | 122.0k / 90.0k / 162 | FillProc zr → sp, 10 levels, 73 % route |
| (earlier) inl_nb2 | dphls_swg_short @3.333 Vivado | −0.058 | 295 MHz | 120.8k / 90.0k | ap_condition net |
Per-process worst slack at 2.6 ns, s2 (base): FillTask −0.648 (FillProc −1.268); **walker not in the worst 200
endpoints (all 200 are FillTask_0/1); measured in the rerun s2_nb2_v26b: WalkTask −0.499 = 323 MHz** (WalkProc −1.131, 10 levels with
MUXF7/F8 = 268 MHz); cu_io −0.404 (reset replica fan-out, 0 levels) (−1.017); LoaderR −0.220 (−0.681); AxiW −0.229
(−0.982); Gather −0.125 (−0.512); LoaderQ +0.264 (−0.527). The walker fix took the walker off the critical list;
the fill cell chain (plain cell, its probe ceiling 319 MHz) is the only limiter left. The enable FF still feeds the
cell's first LUT (the bubble hold), but it is a replicated static FF, not a stall net.
Reading the base run: the over-constrained 2.6 ns target made the base worse than at 3.333 ns (259 vs 295), so the
like-for-like gain is 1.19× (308 / 259) and the gain over the best base number is 1.04× (308 / 295).
**Gate (≥ ~325 MHz OOC): not met** with the plain cell. Chip estimate at 0.63× of one-CU OOC: ~194 MHz (+4 %).

## Step 4: C-slow v4 cell, 2 pair streams per engine (tree `dphls_swg_short3cs/`, frozen `dphls_swg_short3cs_a/`)
Routed here because step 3 left the plain fill cell as the only limiter (308 < 325).
**Design** (fill section of src/short_top.cpp replaced; walker v2, Gather, AxiW unchanged):
- Datapath = notes/swg_short/fill_swg_cs2_gn.cpp (v4 split cell, 2 chain registers per PE, H hold `rp2 ? Hm + z : Hp`,
  per-stream tracker / shadow rings, 2-cycle scanner, deskew 2 (31 - r)), scoring k a register (the probe's kp
  chain was folded by HLS anyway, so this is the measured probe form).
- **Stream = pair parity within the call** (kb even -> stream 0, odd -> 1) = walker set = Gather's `kb & 1`. So the
  walker split, Gather and host are unchanged; an odd pair count per call is just n0 = (n+1)/2, n1 = n/2 at arm.
- **Per-stream walker epoch carry:** already satisfied: the walkers are call-agnostic tasks and never reset the epoch.
- **Control** (column generator from rws words, meta, credit, query staging counters, eop latch, scanner state) is a
  `FCs` struct held as a 2-deep ring (cs0 = stream ph, cs1 = 1 - ph) rotated every cycle; done counters dc[2],
  pending jobs jpend[2]. Arm (call command) only while idle (both streams drained).
- **Loaders:** per engine, per stream FIFOs `qws / rws / metas [N_BLOCKS][2]` (LoaderQ / LoaderR write kb & 1).
- **Store:** set = stream, 4 slots per stream (a stream's pair is in flight ~2x longer), address {slot, column},
  depth 1024 -> **64 B36 per engine (HLS: 128 BRAM_18K per FillTask)**; credit <= 3 outstanding per stream before an
  injection; jobs FIFO depth 4.
- **Bug found in csim and fixed:** the next pair's scan of a stream starts one cycle before the previous scan's last
  compare, so the stream's latched slot must travel with the scanner read register (`scs`), not be read from the
  ring at compare time (all paths read the wrong slot; max cells were right; SWG_STORE_LATE fired).
- New mutants: MUT14 one tracker for both streams (stream swap), MUT15 store into the stage-1 stream's set
  (stream swap), MUT16 query staging shifts on a bubble of its stream. MUT4 = credit one short (slot overrun).

### Gate 4 csim (csimk/cs_*, csim_list_cs.txt, TREE=dphls_swg_short3cs) — PASS
34 exact runs (the w2 list + NB2 adv 601 KB 5 bubbles + slow walkers, full 999 KB 7 multi-call): 0 mismatches,
0 flags (incl. STORE_LATE, JOB_OVERRUN). Mutants: MUT1 218, 2 221, 3 277, 4 272, 5 683, 6 959, 7 363, 8 (no H hold)
1000, 9 906 (+ STORE_LATE), 10 547, 11 950, 13 821 / 1000, **14 438, 15 903, 16 936**; MUT12 flag 200/200.
Cycles (csim rounds per KB-64 call, NB1): full 17.7k vs 17.1k (plain), mix 17.5k vs 17.0k: +3 % per 64-pair call
from the ~2x longer fill latency (lead-in / drain ~ +512 cycles); steady state 256 cycles per pair (2 streams x 512).
HLS (hls/cs_pe256_nb2): every loop II 1 (FillLoop depth 3), no 200-880/885; FillTask est. −1.50 ns, FF est.
120k (plain 59.7k), LUT est. 137.7k, 128 BRAM_18K per FillTask.

### Walker wait-on-full coverage (advisor item): cosim with outs depth 2 / done depth 1 (`-DSWGS_OUTS_DEPTH=2
-DSWGS_DONE_DEPTH=1`, RTL FIFOs w92_d2 / w1_d1 confirmed): NB2 adv 50 KB 3 and NB1 adv 40 KB 4, both csim 0 / cosim 0.

### Gate 4 cosim (cosim/*_csm*.txt; real FIFO depths, multi-call, RTL post-check) — PASS
- The first C-slow PE256 cosims (cosim/*_cs.INVALID_never_simulated.txt, jobs 130169-130175) never simulated: xsim stopped at time 0 with
  "Iteration limit 10000 ... zero delay oscillation" (their "cosim: mismatches=0" lines compared a C-side file, not
  RTL output; ignore them). PE128 C-slow cosim with the normal flow passes (cs128: 8 calls, 1,614 cycles per call,
  exact), and Vivado's check_timing on the routed C-slow CU reports **0 combinational loops** (0 latch loops;
ooc/cs_nb2_v26/timing_summary.rpt), so it is the depth of the time-0 settle at PE256, not a loop.
- `cosim_swgs.sh COSIM_SETUP=1` = cosim_design -setup, then the generated flow by hand: wrapc/cosim.tv.exe (vectors),
  run_xsim.sh with `-maxdeltaid 1000000`, wrapc_pc/cosim.pc.exe (RTL post-check -> cosim_out.txt). Validated at PE128
  (cs128man: 8/8 transactions, cosim_out exact). **Negative control** (`CORRUPT_TV=1`, cs128neg3): flipping bytes of
  the RTL output vector file (sim/tv/rtldatafile/rtl.*.autotvout_gmem2.dat, binary) between xsim and the post-check
  gives "ERROR: Bad TV file" and 14 mismatches, so the post-check really reads the RTL outputs. (neg / neg2 were
  no-ops: wrong file filter, then a text parser on the binary file.)
| run (dphls_swg_short3cs_a) | calls | csim / RTL mismatches | RTL sim end vs plain s2 |
|---|---|---|---|
| NB1 mix 64 s11 KB 4 | 16 | 0 / 0 | ×1.27 |
| NB2 mix 64 s12 KB 2 | 16 | 0 / 0 | ×1.30 |
| NB1 adv 48 s7 KB 5 | 10 | 0 / 0 | ×1.33 |
| NB1 full 64 s3 KB 9 | 8 | 0 / 0 | ×1.21 |
| NB1 mix 48 s13 KB 3 @2/-3/-2/-2 (odd pairs per call) | 16 | 0 / 0 | ×1.37 |
| NB2 adv 50 s7 KB 3 | 9 | 0 / 0 | ×1.40 |
| NB2 adv 50 s9 KB 3, outs depth 2 / done depth 1 | 9 | 0 / 0 | |
Cycles: the C-slow pipeline is ~2x longer per pair (inject -> job ~1,030 cycles vs ~515), which costs 21-40 % per call
at these tiny KBs (2-9 pairs per engine per call) and nothing in steady state (2 streams x 512 = 256 cycles per pair).
The csim cycle model reproduces the trend, slightly pessimistic (KB 4 ×1.34 vs RTL ×1.27; KB 9 ×1.27 vs ×1.21);
at **KB 256 (headline)**: 66,754 vs 66,239 rounds = **+0.8 %**; KB 64: +3 %; KB 1250 ~+0.2 %.

### Gate 4 OOC: one NB2 CU (ooc/cs_nb2_v26, job 130176; HLS 3.333 ns, Vivado 2.6 ns; routed.dcp kept) — PASS
| run | WNS @2.6 | ≈ Fmax | LUT / FF / BRAM_18K | worst paths (all within 0.05 ns) |
|---|---|---|---|---|
| **cs_nb2_v26** (steps 1+2+4) | **−0.053** | **377 MHz** (2.653 ns) | 120.0k / 141.9k / 290 | FillTask control → store BRAM ADDR (2 levels, 88 % route) −0.053; BRAM → words FIFO −0.037; WalkTask r → A0 CE (6 levels) −0.033 |
| s2_nb2_v26b (steps 1+2) | −0.648 | 308 | 125.2k / 91.4k / 162 | FillTask cell chain 10 levels −0.648; WalkTask −0.499 (323 MHz); fill alive → rws read CE −0.565 |
| base_nb2_v26 (dphls_swg_short) | −1.268 | 259 | 122.0k / 90.0k / 162 | FillProc cell chain; WalkProc −1.131 |
Per process, cs (slack @2.6): FillTask −0.053, WalkTask −0.033, cu_io +0.021, LoaderR +0.039, LoaderQ +0.136,
Gather +0.172, AxiW +0.193. The cell is no longer near the top; the whole CU is flat at ~375 MHz.
vs the base: 1.46x same flow (377 / 259), 1.28x vs the base's best OOC number (377 / 295 @3.333).
Resources: LUT −4 % vs the plain free-running build; FF +55 % (141.9k per NB2 CU); BRAM_18K 290 per NB2 CU (fill 128
per engine = 64 B36). 8 engines (NB2 x NK4): ~568k FF, 4 x 290 = 1,160 BRAM_18K = 580 B36 of 1,344; 10 engines
(NB2 x NK5): 709k FF, 725 B36.

## Recommendation (hand-back): build a chip of dphls_swg_short3cs_a
One-CU OOC 377 MHz ≥ 325 (fill, walker, store all flat at ~375 MHz).
**Chip expectation:** the 185.9 MHz chip's next limiters after fill / walker are cu_io (−1.442 ns @3.33) and AxiW
(−1.417), i.e. ~209 MHz, then LoaderR (−1.201) / Gather (−1.118) / LoaderQ (−0.964, the `n_kb` paths); these are
~90 % route, untouched by this work and positive-slack in every one-CU OOC. So expect **~205-215 MHz → ~410-430
GCUPS (+10-15 %)** with 8 engines at KB 256 (cycle cost +0.8 %). The fill/walker-limited ceiling at the 0.63
chip/OOC ratio would be ~237 MHz → ~473 GCUPS (+26 %) only if those I/O paths are also fixed (next work item:
AxiW / cu_io / loader `n_kb` paths). Risks: 0.63 comes from the plain design (C-slow adds 55 % FF, 2x B36).
Commands (not submitted; the user/coordinator decides). Same flow as the 185.9 MHz chip (FREQ 300, SSI placement),
post-route tcl copy with the task names:
```
# 8 engines (NB2 x NK4; like-for-like with the 374.0 GCUPS row); m_axi bundles x CUs = 4 (gmem0-3) x 4 = 16 <= 33 (HBM: 3 channels per CU)
sbatch -J s3cs_chip -c 8 --mem=64G scripts/submit.sh "DPHLS=dphls_swg_short3cs_a TAG=swgs3cs FREQ=300 \
  RW_POST_TCL=post_route_short3.tcl RW_PLACE_DIR=SSI_SpreadLogic_high bash notes/swg_short/build_hw_swgs.sh hw 256 2 4 256 bin"
#   -> builds/la_bin_pe256_nb2_nk4_L256_swgs3cs/
sbatch -J s3cs_card -c 4 --mem=48G -w node06 --dependency=afterok:<chip job> scripts/submit.sh \
  "bash notes/reloc/card_wait_then.sh bash notes/swg_short3/swgs3_card.sh la_bin_pe256_nb2_nk4_L256_swgs3cs"
#   -> logs/swg_short3/card_la_bin_pe256_nb2_nk4_L256_swgs3cs.log (stops on any mismatch or SWGS_DROP_FLAG)
# optional 10 engines (NB2 x NK5, 4 x 5 = 20 bundles): same with "hw 256 2 5 256 bin" (only if 129553's 10-engine layout routes well)
```
Host unchanged (host/bin/host_la_evloop_kb_swgs_nb2_L256): the call interface, output format and the walker /
Gather pair order are unchanged; the drop flag rides in tb_i bit 15. Checks: `grep -i freq builds/<b>/*.xclbin.info`,
`builds/<b>/impl/proc_worst_{FillTask,WalkTask}.rpt`, `grep -E "== |check|DROP|STOP|CARD_DONE" logs/swg_short3/card_<b>.log`.

## Open items / caveats
- csim cannot see ordering between the per-call command and early qws / rws / metas data (loaders run first in csim);
  multi-call cosims cover it (all exact).
- The PE256 C-slow RTL needs `-maxdeltaid` in xsim (time-0 settle); hardware is unaffected (PE128 passes the normal flow).
- `dphls_swg_short3cs/` (working) and `dphls_swg_short3cs_a/` (frozen, the one tested) are identical (both carry csim-only CSDBG trace prints); build from `_a`.
- Scripts used by no running job; `scripts/tcl/post_route_short3.tcl` and `notes/swg_short3/swgs3_card.sh` are new
  files; nothing under notes/swg_short or dphls_swg_short was edited. No jobs were cancelled.

## Interpretations made (for the coordinator)
- Drop flag: only the `jobs` write can lose data, and it is now a lossless hold-and-retry; the flag records any failed
  jobs `write_nb` (never expected under the credit). The words `write_nb` failing is designed flow control (not
  counted). The flag reaches the host as tb_i bit 15 (host binary unchanged; tb + swgs3_card.sh detect it).
- Step 2 went beyond the listed options: besides removing the 64:1 window read (aligned columns), the walker became a
  free-running, call-agnostic hls::task (its chip worst paths started at the pipeline enable / alive). MUT7 was
  redefined (epoch restart per job) since the walker has no per-call init any more.
- Step 4 stream mapping: stream = pair parity, so "per-stream walker epoch carry" is the existing call-agnostic
  walker; the host and Gather are unchanged; odd pair counts split (n+1)/2 / n/2 at arm.
- OOC runs use HLS 3.333 ns (as the chip's FREQ 300) with Vivado at 2.6 ns (`config_export -vivado_clock`), so WNS
  gives an Fmax estimate instead of a met-target lower bound. Over-constraining hurt the base (259 vs 295 @3.333).
- Large files: ooc/s2_nb2_v26b/routed.dcp and ooc/cs_nb2_v26/routed.dcp (76 MB each): do not commit.
