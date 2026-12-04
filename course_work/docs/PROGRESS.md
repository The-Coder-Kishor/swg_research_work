# PROGRESS — Radix-3 packed traceback on DP-HLS (Alveo U50)

Repo: `/home/aditya.shankar/genomic_ternary_packing_idea` (git, local; shared /home NFS, visible from node08)
DP-HLS upstream: `third_party/DP-HLS` (shallow clone, commit e9af2a4, "add updated paper link - 2"); not modified in place — our fork of the back-end lives in `dphls/`.

## Recon (Phase 0) — 2026-10-10

### Toolchain
- Env: `source ~/.bashrc; u50` → Vitis **2025.1** (SW Build 6137779, 2025-05-21), XRT **2.14.384** (2022.2 branch) at `/home/Xilinx/opt/xilinx/xrt`, license `2100@rce.iiit.ac.in`.
- No `vitis_hls` binary in 2025.1: HLS runs via `vitis-run --mode hls --tcl <file>` (csim/csynth/cosim) or `v++ -c --mode hls`; kernel `.xo` via `v++ -c -k`.
- Platform: `/home/Xilinx/opt/xilinx/platforms/xilinx_u50_gen3x16_xdma_5_202210_1/xilinx_u50_gen3x16_xdma_5_202210_1.xpfm`.
- `xbutil` does NOT run on the RHEL8 compute nodes (missing libboost_filesystem 1.71) → all XRT host builds + runs happen on node08 (Ubuntu 20.04, glibc 2.31).
- csim: plain `g++ 8.5 -std=c++14 -I/home/Xilinx/2025.1/Vitis/include` compiles DP-HLS kernels fine (verified: global_linear 256x256, PE=32 runs).

### Cluster
- Single partition `debug`, no walltime limit, DefMemPerCPU=3000M. Nodes: node01 (64c/384G), node02-03 (96c/192G), node04 (64c/192G), node05 (48c/192G), node06-07 (48c/512G), node08 = FPGA host (drained in Slurm; use via ssh only).
- `scripts/submit.sh` = sbatch template (excludes node08). Test job 105300 OK on node06 (v++ 2025.1 visible).
- Node-local scratch `/scratch/$USER` (608 GB free on node06; 1.7 TB on node08).

### Card (node08)
- `xbutil examine`: U50 at **0000:02:00.1**, shell `xilinx_u50_gen3x16_xdma_base_5` → matches platform `xilinx_u50_gen3x16_xdma_5_202210_1`. Also a VCK5000 at 0000:82:00.1 (not ours; host must select the U50 by BDF).

### DP-HLS codebase (global linear = Kernel #1)
- Front-end: `kernels/global_linear/{params.h,kernel_global_linear.cpp}`. `tbp_t = ap_uint<2>`; TB_LEFT=1, TB_DIAG=2, TB_UP=3 (0 = placeholder, unused) → 3 live states, radix-3 applicable.
- PE tie order (`GlobalLinear::PE::Compute`): max=ins(left); if max<match → diag; if max<del → up. So ties: LEFT beats DIAG beats UP... precisely: left wins any tie with left; diag wins diag==up ties.
- Score type `ap_fixed<16,10>` (wraps at ±512). Penalties are runtime inputs.
- TB memory: `tbp_t tbp_matrix[PE_NUM][TBMEM_SIZE]`, `array_partition cyclic factor=PE_NUM dim=1` → one bank per PE, `TBMEM_SIZE = (MAXQ/PE)*(MAXR+PE-1)`. Each wavefront all PEs write the same address `p_col_offset` (predicated). 256/256/PE32: 2296 x 2b per bank (4.6 Kb in an 18Kb BRAM); PE64: 1276 x 2b.
- Traceback: `Traceback::TracebackFixedSize` (include/traceback.h): sequential, II=1 target, reads `tbmat[pe][col]` with runtime pe → mux over PE banks. Diagonal = col-2 (same chunk), up/left = col-1; chunk crossing pe 0→PE-1 subtracts chunk width.
- Top `seq_align_multiple_static` (src/seq_align_multiple.cpp): no interface pragmas (defaults → m_axi), copies in, N_BLOCKS unrolled AlignStatic, copies traceback stream out (`tbr_t` 3-bit per step, MAXQ+MAXR per block). Not dataflow: one invocation = N_BLOCKS alignments, sequential phases.
- `MAX_QUERY_LENGTH % PE_NUM == 0` static_assert → N_PE ∈ {60,65} needs max length multiple of 60/65 (e.g. 240/260); handled in E3.
- F1-specific: `py-hls/parallel_compile.py` clones aws-fpga + `vitis_setup.sh`, `DEVICE=$AWS_PLATFORM`; Makefile template uses OpenCL `xcl2`; `create_afi.sh`; part `xcvu9p`. No `sp=` connectivity at all (defaults).
- Upstream host `src/hosts/host_global_linear.cpp`: **layout bug** — fills `querys[i*MAXQ+j]` (block-major) while kernel reads `querys[pos][block]` (pos-major). Only correct when N_BLOCKS=1. Our host fixes this.

- Paper throughput (3.51e6 aln/s for (64,16,4)) is **cosim-derived**: `compute_throughput.py` = clock / cosim cycles × N_B × N_K. Not hardware-timed. Our hardware numbers include XRT launch overheads; REPORT must say so.
- Upstream branches (devel, tiling, software_tiling, bsw-optimizations, artifact_evaluation, ...) checked: none is a better base. See `notes/baseline_and_prior_work.md` (subagent research): keep DP-HLS; no prior radix-3 traceback packing found (closest: llama.cpp TQ1_0 ternary weights 5/byte).
- Chose `compile_configs/global_linear/design/params.h` (what the paper built): `type_t = ap_fixed<16,12>` (int range ±2048), Penalties {mismatch, match, linear_gap}. Default scoring in our runs: match +2, mismatch -3, gap -1 (DP-HLS host values). Oracle flags any fixed-point wrap (`oracle_wrapped`), so overflow can never pass as correct. Long lengths (E4 ≥1024) will need a wider type_t applied to all designs.

## Decisions
- Variants are compile-time (`-DTB_SCHEME=0/1/2`, `-DTB_IMPL=0 auto/1 bram/2 uram/3 lutram`) in ONE source tree (`dphls/`), so the three designs differ only in `include/tb_mem.h` + `ArrangeTBP`; every build records its git rev. (Brief suggests branch-per-variant; a macro on a single commit is a stricter one-variable comparison.)
- Ports: explicit m_axi bundles (`-DU50_BUNDLES`): gmem0 seqs→HBM[3k], gmem1 lengths/penalties→HBM[3k+1], gmem2 tb out→HBM[3k+2] for CU k.
- Host: XRT native C++ (`host/host_gl.cpp`), built + run on node08 only.

## Findings so far (csynth, Vitis 2025.1, PE∈{32,64}, L=256, NB=1)
- All three schemes: wavefront loop II=1. Csim bit-exact vs oracle for PE ∈ {5,7,8,16,64}, schemes 0/1/2.
- perpe: 1 BRAM18 per PE bank (PE=64 → 64 BRAM18, NOT LUTRAM as the paper reported for F1).
- bin/r3 merged with TB_IMPL auto: HLS picks **URAM** (bin: 1/2 URAM @ PE32/64; r3 also 1/2 URAM → no difference, URAM is 72 b wide: 128 b vs 104 b both need 2).
- BRAM-forced (`_bram` builds): bin 15 BRAM18 @PE32 & @PE64, r3 15 @ both (HLS report count; Vivado may pack differently — check post-route).
- r3 v1 used 18–31 DSPs for the constant multiplies → fixed with shift-add encoder + table decoder.
- r3 v2 TracebackLoop II=2 (decoder ROM read latency on the address recurrence) → v3 fully partitions the tables (pure LUT logic); HLS running.

- E6 (single 72-b TB port, `-DTB_PORT_BITS=72`, partitioning forbidden, ram_1p): HLS wavefront II — PE36: bin 1 / r3 1; **PE45: bin 2 / r3 1**; PE64: bin 2 / r3 2. (Without `array_partition off=true` HLS silently splits the memory into 2 banks = adds a port.)
- Toolchain gate PASSED 15:10: vadd built with v++ 2025.1 runs on U50 under XRT 2.14 (`hw/vadd_gate`). Link-time catch: v++ calls `$XILINX_XRT/bin/xclbinutil`, which needs boost 1.71 (missing on RHEL) → compile jobs `unset XILINX_XRT`; `scripts/rescue_failed.sh <jobid>` re-packages builds that died only at that step.
- **Open problem: RTL cosim truncates traceback streams** (all schemes incl. unmodified perpe; csim exact). PE8/NB2/L64: 69/120 pairs wrong, outputs end after 64 rows (=first 128 B = 2×512-b beats). Explicit m_axi depth: no change. `max_widen_bitwidth=8` on tb_streams: 9/120 wrong (varying cut points). NB=1: 35/60 wrong, cut at 64 entries. Hypothesis: m_axi write path of `WriteTBP` (gmem2) or cosim AXI model; hardware smoke run will tell if it is real.

- **Kernel clock root cause (fixed 17:10):** passing `--kernel_frequency 250` (or `0:250`) makes v++ 2025.1 implement this 2022.1 platform's kernel clock at 10 ns; auto-scaling then derives ~112 MHz from a platform CDC max-delay path. Without the flag, impl targets the platform 300 MHz and auto-scales to what the design achieves (perpe PE32: **258.4 MHz**). New standard: no frequency flag; report each design's achieved Fmax; for iso-frequency runs re-stamp DATA_CLK to 250 MHz with xclbinutil (legal when achieved ≥ 250).
- Hardware correctness so far (all bit-exact, 0 mismatches): perpe/bin/r3 × PE32/64 NB1 (10k each, @~112 MHz, `results/old112/`), perpe PE32 NB4 (10,001, @110 MHz), perpe PE32 NB1 @258 MHz (10k mix + 20k full).
- First real throughput: perpe PE32 NB1 NK1 @258 MHz, 256×256 random: 40.8k aln/s kernel-only, 36.1k end-to-end ⇒ ~24.5 µs per invocation vs ~15 µs of kernel cycles ⇒ per-launch overhead matters at NB=1.
- `builds_112mhz/` holds the mis-clocked builds (area numbers still informative; not used for throughput/Fmax).
- Node scratch access: `scripts/onnode.sh <node> '<cmd>'` (srun --overlap into own job, else 1-CPU job) — owner's instruction.

- **Cosim cycle counts** (PE32 NB1 L256, 3 full 256×256 pairs, xsim): latency 4,516 (bin) / 4,532 (r3) / 4,540 (perpe) cycles per invocation; interval ≈ latency + 32. Hardware at 250 MHz measures 24.6 µs ≈ 6,150 cycles per invocation with ≥2 runs in flight ⇒ ~1,600 cycles (~6.4 µs) per call is XRT/launch + m_axi latency not modelled by cosim. The packing schemes differ by <0.6 % in cycles (bin is 24 fewer: shorter address pipe).
- **node04 cannot link** (18:45): every v++ link on node04 failed in synthesis of the platform's encrypted IP `clk_metadata_adapter_v1_0` ("[Synth 8-5809] Error generated from encrypted envelope"), although the file is byte-identical to the one that synthesizes on node01/03/06. 7 builds lost → excluded node04 in submit.sh, resubmitted as 105468–105479.
- **E3 first trio, PE36 L252 NB1 (post-route, native clocks):** perpe 257 MHz / 11.2K LUT (3.0K LUTRAM: Vivado maps the 36 tiny banks to LUTRAM) / 3 BRAM; bin 253 MHz / 8.0K LUT / 1 URAM; **r3 220 MHz** / 8.1K LUT / 1 URAM. r3 worst path = traceback recurrence URAM CLK→read→radix-3 digit select (MUXF7/F8)→next ADDR, 3.96 ns vs 3.37 ns for bin (same path, no decode). This is a genuine cost of decoding on the II=1 traceback loop; candidate fixes: register the read (TB II=2, TB is ~11 % of cycles) or speculative/one-hot digit select. Iso-frequency comparisons therefore use min(Fmax) of each trio, not a fixed 250 MHz (restamp_clock.sh refuses to overclock).
- `scripts/campaign.sh <build>`: standard run set corr (mix 10k) / edge / tput (full 20k, median of 5) / pwr (60 s, 1 s sampling).

- **Host fix (19:04):** 4 KiB sub-buffer stride → 64 B. 100k-pair runs had aborted (400 MB per input arg > one 256 MB HBM PC), and end-to-end numbers were padded ~8× in PCIe bytes. With 64 B: bin36 100k full is bit-exact, 42.8k aln/s kernel, 42.7k e2e (previously ~38k e2e). Older runs → `results/host4k/` (correctness and kernel-only still valid). Campaigns are being re-run.
- run_hw.sh: dataset + oracle cached in `data/cache/` (gitignored) and built *outside* the card lock; the oracle runs in parallel chunks (bit-identical to serial).
- **E3 PE45 (L270):** perpe 243 MHz (score path), bin 238 MHz (score path), **r3 217 MHz (traceback URAM→decode→ADDR path again)**. Width quantization shows up as predicted: bin's 90-b word → 5 RAMB36 (180 Kb); r3's 72-b word → exactly 1 URAM. mem_model reproduces every completed build's allocation (tools/mem_check.py).
- **r3 Fmax fixes being built** (bit-exact in csim, PE 7/36/45/64):
  - `TB_SPEC_NEXT=1`, all schemes: the next-address candidates are computed from registered state, and the pointer only selects among them. This takes 2×CARRY8 off the recurrence.
  - `TB_R3_DECODE_ALL=1`, r3 only: decode-first. Each PE position's digit is a fixed 8-input function, followed by the same PE:1 2-bit select as bin.
  - Builds: spec bin36 105488, spec r3_36 105489, specda r3_36 105491, specda r3_45 105492, spec bin45 105493.
- E7 hw builds queued at low priority: PE64 NB4 × TBCH {1,2,4} × bin/r3, 105482–105487. Stall methodology: the original formula 1 − cycles(on-chip)/cycles(E7) is INVALID (E7 has no traceback phase, so bin E7 at 4 pairs/call beats on-chip). E7 is launch-bound (~45k calls/s per CU); the write demand is reported analytically instead (REPORT §4). Write bandwidth = TB bytes / kernel time (host reports `tb_write_gbps`).
- Memory, not CPU, is the cluster bottleneck: a link peaks at ~29 GB (Vivado RSS 16.6 GB), and node02 is memory-full.

- **E3 NB1 hardware (19:30, new host, 100k full 256-class pairs, median of 5; all bit-exact incl. 10k mix + edge):**
  PE36 perpe 42.95k / bin 42.83k / r3 38.42k aln/s kernel (257/253/220 MHz); PE45 40.57k / 40.55k / 38.37k (243/238/217 MHz).
  **Iso-frequency** (perpe, bin re-stamped down to r3's clock): PE36 @220 38.48k / 38.41k / 38.42k; PE45 @217 38.33k / 38.34k / 38.37k → per-cycle throughput identical within 0.2 %; the whole NB1 r3 deficit is its Fmax (traceback decode path).
  Board power ~14.65 W for every design (idle ~14.5–14.6 W): at NB1 the kernel's share is below sensor resolution.
  Other Fmax: bin32 249, r3_32 223 (TB path again), perpe60 247, perpe64 241; E6 bin45 p72 224 MHz.

- **E2 first point, PE64 NB4 NK4 (16 blocks), bit-exact 100k:** bin 185 MHz → 473k aln/s kernel / 451k e2e; r3 **198 MHz** (both limited by the wavefront path; r3 is not slower here) → 478k / 455k. Board power 16.4 W both (~29k aln/J). The 7 % r3 clock lead gives only +1 %: at 185 MHz r3 = bin within 0.4 % (r3 re-stamped: 471.9k vs 473.3k; one CU 156.4k vs 157.1k).
- **Why throughput stops tracking Fmax at NB4:** clock sweep (re-stamped 120/150/185/198 MHz) with T_call = a + c/f gives perpe36 NB1 a = 5.9 µs, c = 4,439 cycles (clean linear fit). r3 NB4 one CU gives a ≈ 4.2 µs, c ≈ 4,070 cycles, but the curve flattens at 185–198 MHz near ~25 µs per call (≈39k calls/s per CU). With all 4 CUs each CU drops to 29.6k calls/s (≈118k calls/s card-wide), a shared launch/command-rate ceiling (the card reports the DATA_CLK change, so it is not a re-stamp artifact). A per-CU issuing-thread host did not change it (same within ±2 %), so the bottleneck is not host issue order. Consequence: at NB4 the designs are throughput-equal; larger N_B amortizes launches (NB8/10 pending).

- **2026-10-11 (all queued builds finished; auto campaign ran 29 builds, bit-exact except r3 E7):**
  - **r3 E7 bug.** The Writer dropped the final partial beat when the last 104-b word straddled a 512-b beat
    (bin's 128 b divides a beat). Fixed in d48fbbc and csim-verified at PE64 NB4 (0 mismatches on 10k mixed +
    edge). The old runs are moved to `results/e7_r3_tailbug/` and the builds renamed `*_tailbug`. **Rebuild not
    submitted** (submission was blocked this session; waiting on the user).
  - E3 completed:
    - PE60: perpe 247 / bin 248 / r3 239.
    - PE64: 241 / 206 / 224. r3 is TB-limited; bin and perpe are limited by the wavefront path.
    - PE65: 184 / 217 / 211, wavefront path for all three.
    - PE128: 206 / 202 / 186, wavefront path.
    - Iso PE32 @223: 36.70k / 36.75k / 36.68k. Iso PE65 @211: bin 42.37k vs r3 42.32k.
  - E2:
    - NB8: perpe 161 MHz / 856k, bin 181 / 907k, r3 181 / 859k aln/s. NB8 ≈ 1.9 × NB4, so throughput still
      follows the call-rate ceiling.
    - NB10: all three run ~53–55k aln/s (~15× slower per call). The suspected cause is the N_B=10 `[L][N_B]`
      I/O arrays widening only to 16 b (`hls/csynth.rpt` M_AXI section). Clocks: perpe 140, bin 180, r3 182 MHz.
    - LUT at NB10: perpe 513k (59 %), bin/r3 355k. The HBM clock is auto-scaled at NB≥4 (`clock_scaled_to_mhz`).
  - E6 hw PE45 72-b port: r3 241 MHz, II=1, 40.65k aln/s; bin 224 MHz, II=2, 28.85k.
  - E7 bin: ch1/2/4 = 181.5k / 186.5k / 186.1k aln/s, 3.7–3.8 GB/s. This is launch-bound.
  - spec/specda: see DESIGN.md.
  - `tools/mem_check.py` now uses per-(PE,L) baselines, because the report is depth-truncated at PE≥60 and the perpe
    bank rows are missing there. `parse_reports.py` records scaled system clocks by name.
  - REPORT.md drafted.
  - **Next (needs builds):** NB16 trio, r3 E7 ×3, E4 L512–2048, E5, an E7 variant with many pairs per call.

- **E4 long tiles, the memory-bound regime (2026-10-11, user direction):** standard global alignment with full
  traceback on long-read tiles of 1–2 kb, the GACT/Darwin-style tiling of ONT/PacBio reads. Traceback memory grows
  with L².
  - **Fix for all schemes, `-DLONG_TILE`:** `type_t` = ap_fixed<16,16> (integer scores; the old ±2048 range wraps at
    L=2048), `idx_t` = int (TBMEM_SIZE = 34,800 > short), and INF/NINF = ±30000. Host is built with frac_bits 0 and
    int32 lengths; the oracle uses `--int-bits 16`. run_hw.sh detects this from build_params.txt, and caches are now
    keyed `_ib<bits>`.
  - **csim at PE128 L2048, perpe/bin/r3:** 15 edge + 12 mix pairs each, 0 mismatches. r3 L1024: 30 mix, 0
    mismatches. Without LONG_TILE, bin L2048 edge has 6/15 mismatches, so the fix is required.
  - **Width choice:** PE128, where bin's 256 b needs 4 URAM columns and r3's 208 b needs 3.
  - **mem_model per block:**
    - L2048 (depth 34,800): bin 36 URAM, r3 27 URAM, perpe 320 RAMB36-eq.
    - L1024 (depth 9,208): bin 12, r3 9, perpe 128.
  - **Pre-registered predictions:** about 45k cycles per alignment per block, so about 4k aln/s per block at 180 MHz.
    - **Iso-memory:** bin NB4 NK3 (12 blocks, 432 URAM) ≈ 48k aln/s vs r3 NB4 NK4 (16 blocks, 432 URAM) ≈ 64k, i.e.
      **+33 %**.
    - **Max-fit:** bin 16 blocks (576/640 URAM) vs r3 20 blocks (540) ≈ 64k vs 80k (+25 %).
    - perpe fits at most about 4 blocks on BRAM.
    - L1024 is LUT-bound for both (~40 blocks), so the prediction there is no r3 gain.
    - Calls/s ≈ 12–20k, far below the ~118k launch ceiling, so that artifact disappears at this length.
  - HLS-only URAM check (`_hlsu`, TB_IMPL=2) is running: 105557 bin, 105558 r3, 105559 perpe.
- **2026-10-12: measurement bug, the host's inflight=4 starved multi-CU builds.** All E4 builds were bit-exact on hardware.
  - **First E4 numbers came in far under prediction:** bin NB4 NK3 at 18.2k aln/s, r3 NB4 NK4 at 14.5k, with ±25 %
    rep-to-rep spread.
  - **CU scan (bin L2048):** `--nk 1` = 52.1k cycles/call, the same as NB1, so the 4 blocks do run in parallel.
    `--nk 2` scales linearly. At ≥3 CUs it collapses.
  - **Per-CU finish times** (`HOST_CU_TIMES=1`) show random CUs idling up to 3× the ideal 0.476 s, a different
    CU each rep.
  - **Queue depth fixes it:**
    - inflight 1–2 is worse.
    - inflight 16 → 0.48–0.94 s.
    - inflight 64/128 → every CU at 0.478 s ± 1 %.
    - So the cause is host/driver dispatch latency (XRT 2.14 KDS), not the device. Card at 17.5 W and 43 °C rules
      out throttling; node08 has 40 idle cores.
  - **Effect at inflight 64:**
    - PE64 NB4 NK4 L256 unchanged (474.9k, launch-bound).
    - NB16 1.38M → 1.75M.
    - L1024 bin 100k → 147k, r3 86k → 133k.
    - L2048 bin 18.2k → 32.6k, r3 14.5k → 41.8k.
  - **Action:**
    - campaign.sh now passes `--inflight 64` for tput/pwr (not E7, whose ring has 32 slots).
    - Every NK>1 tput/pwr is being rerun.
    - The old files are archived in `results/inflight4/`; the diagnostic runs are in `results/diag/`.
    - NB1 results are unaffected (single CU, ideal).
    - The E2 NB8/NB10 rows and the "NB10 I/O collapse" claim are suspect until rerun.
- **2026-10-12: E4 results (inflight 64, all bit-exact).**
  - **Post-route URAM per block:** bin 36, r3 27, exactly the model. Iso-memory pair: 432 = 432.
  - **Iso-memory, L2048:** bin 12 blocks @142 → 31,749 aln/s; r3 16 blocks @135 → 41,174.
    - **+29.7 % native**, +32.7 % with bin re-stamped to 135 (ideal 33.3 %).
    - aln/J +20 %.
  - **NB1 L2048 iso-clock:** bin@149 2,816 vs r3 2,815; @119 all three 2,244. Per-cycle work is identical.
  - **L1024 control:** bin 147.3k @177 vs r3 133.0k @155; @155, 133.1k vs 133.0k. No gain, as predicted.
  - **Predictions:** ratio confirmed. Absolutes ~35 % low (52k cycles per alignment, 135–142 MHz vs the assumed
    45k @180). perpe fits 2 blocks, not 4 (512 RAMB36 per block).
  - **E2 after rerun:**
    - NB10 collapse confirmed (132–136k).
    - NB8 bin = r3 = 940k.
    - NB16 bin 1.61M; r3/perpe NB16 failed P&R.
  - **E7 r3 rebuilt:** bit-exact, 182/193/193k vs bin 182/187/186k; still launch-bound.
  - **Queue depth checked on single CU:** NB1 L256 and E7 unchanged.
  - Max-fit pair running: 105571 (bin NB4 NK4) and 105572 (r3 NB4 NK5).
- **2026-10-12: bias audit (recorded, per user: "record your biases, not act on all").** Full list in REPORT §3a.
  1. PE128 was chosen where r3 needs 3 URAM columns vs bin's 4. The structural limit is +25 %, not +33 %; PE64
     gives 0.
  2. bin was never tuned for GCUPS over PE. The model says bin PE256 beats the r3 PE128 headline.
  3. Iso-memory at 432 URAM is not chip-max.
  4. The full-matrix 2 kb tile is what creates the memory-bound regime. It is a published size (GACT-X 1,920), but
     long-read assembly uses T = 300, where nothing binds.
  - Acted on (submitted before the user's note): PE256 bin/r3 builds 105577–105580 and csim 105576. Nothing else is
    to be launched without asking.

- **2026-10-12 (later): max-fit second attempt + follow-ups launched (user: "start the other objectives in parallel").**
  - r3 NB4NK5 `_spec`: 97 MHz, 29,965 aln/s (no help at 99 % URAM). bin NB3NK5: 114 MHz, 5,605 aln/s, invalid —
    N_B=3 gets no m_axi widening/bursts (HLS interface report); same mechanism as NB10 (×2 widening only).
    Replacement bin NB2NK7 (14 blocks, 504 URAM) = 105581.
  - PE256 NB1 L2048: bin 154 MHz / r3 152 MHz, both 4,262 aln/s, identical to 5 digits despite 154 vs 152 MHz (clocks confirmed on the card). Restamped bin to 100 MHz: 2,864 aln/s, so clock-sensitive (t ≈ 24 µs + 32.5k cycles/f). Why bin and r3 match exactly is unexplained (open; diag in results/diag/).
  - Follow-up tracks started as subagents, each in its own source tree, HLS-only until approved: affine packing
    (`dphls_affine/`, `ga_` builds), SW without END (`dphls_local/`, `sl_` builds), Fmax-engine model (analysis
    only). `build_hw.sh` takes DPHLS/KERNEL/PREFIX env (defaults unchanged).

- **2026-10-12: follow-up tracks returned** (affine, SW, Fmax model, E5; see REPORT §3a/§10, IDEAS #4/#6/#7).
  Per-CU timing diag: r3 20-block η = 0.81 is host dispatch jitter (best rep 37.0k = clock prediction), REPORT §8.
  Subagents stayed in their own trees (no diffs to dphls/, host/, tools/nw_ref*). E5 hardware run blocked by the
  permission classifier, awaiting user.

- **2026-10-12 evening: chip-max result.** bin NB2NK7 (14 blocks, 504 URAM) 146 MHz 37.0k aln/s → r3 best (16
  blocks, 41.2k) is +11 % per chip, not +30 % (that is iso-memory). bin PE256 12 blocks 97 MHz 32.5k; r3 PE256
  16 blocks failed routing. E6 PE36/PE64: bin wins on clock, per-cycle equal. E5 on hardware bit-exact (1.28M
  tiles at L256, 24.6k at L2048): L256 bin = r3 = 11.4k reads/s; L2048 r3 7.13k, bin 5.69k (14 blk) / 5.62k (12).
  My in-place edit of build_hw.sh broke 105579's copy-back (bash reads scripts incrementally); rescued from node01.

- **2026-10-13: all five follow-ups approved ("Do all") and launched.** r3 symmetric topology NB2NK8 106815 /
  NB2NK9 106816; r3 NB4NK5 TB loop II=2 + URAM latency 2 (`-DTB_II=2`, HLS confirms II=2, depth 3) 106817;
  SW r3+origin NB1 106818, SW pair bin+END NB4NK3 106819 / r3+o2 NB4NK4 106820; affine NB1 bin 106821 / r3
  106822. bin 15 blocks (NB5 padded to 8 I/O lanes x NK3, `dphls_pad/`) and SW/affine host+oracle paths are
  with two subagents. E5 also run on the 64-block L256 builds (bin and r3 NB16NK4).

- **2026-10-13: follow-ups done, all bit-exact, headline unchanged (r3 +11 % per chip).** r3 NB2×NK8 133 MHz
  38.2k, NB2×NK9 111 MHz 35.8k, NB4×NK5 TB II=2 125 MHz 39.7k. bin 15 blocks via I/O padding (`dphls_pad/`):
  NB3→4×NK5 120 MHz 32.5k, NB5→8×NK3 68.6 MHz 17.3k. SW: r3+origin NB1 150 MHz bit-exact; bin+END 12 blocks
  32.1k; r3+origin 16 blocks failed routing (LUT-bound). Affine NB1: 72 vs 63 URAM, r3 −7 % clock, ≤ +6 %/chip.
  E5 bin 64 blocks L256: 17.3k reads/s.

- **2026-10-13 (afternoon): next round, in the approved order.** (1) Non-degenerate scoring 2/−3/−2 on existing
  bitstreams via new `scripts/run_hw_score.sh` / `campaign_score.sh` (scoring in cache key and result name); pilot
  r3 16 blocks corr 10k bit-exact, oracle differs from 2/−3/−1 on 98 % of pairs. (2) 1-bit plane noted only
  (IDEAS #8, user: nobody runs that scoring). (3) Fixed-cycle cuts, HLS-only, `dphls_fast/` (subagent). (4) Extra
  implementation runs for the chip-max points, strategies Performance_Explore / Performance_ExtraTimingOpt
  (confirmed in `_vivado_impl_props.tcl`): r3 4×4 106895/106898, bin 2×7 106896/106899, bin pad4 106897/106900.
  (5) SLR placement / streaming reader held until 1–4 report.
- **2026-10-13 (evening): fixed-cycle cuts done, HLS only.** `dphls_fast/`, five flags; 50.4k → 38.3–38.6k
  cycles per L2048 alignment, bit-exact in C-sim (553 runs) and byte-identical to `dphls`; same saving for r3 and
  bin, so the ratio holds. `FAST_TBOUT=1` alone breaks bursts; `FAST_TBOUT≥2` needs `FAST_INST` at NB>1 or blocks
  serialise. Hardware build not launched (awaiting user). Commit 881d2efa.

## Running (18:50, no clock flag)
- NB1 L256: bin32 105449, r3_32 105450, perpe64 105451, bin64 105472, r3_64 105473 (perpe32 = `..._clkA`)
- Phase1/E2 PE64 NK4: NB4 105422-24; NB8 perpe 105425 / bin 105426 / r3 105471; NB10 bin 105468 / r3 105469 / perpe 105470
- E6 hw PE45 L270 p72: bin 105431, r3 105477
- E3: PE45 105436-38, PE60 perpe 105439 / bin 105474 / r3 105475, PE65 perpe 105476 / bin 105459 / r3 105460, PE128 perpe 105461 / bin 105478 / r3 105479
- clkC/clkD done: both 258 MHz = same as no flag (only `--kernel_frequency` triggers the 10 ns bug).
## Next
- Confirm vadd + smoke baseline on node08; build bin/r3 smoke; Phase 1 scaling builds.
- node05: /home not mounted (jobs exit 127, no log) -> excluded in submit.sh
- **2026-10-14: user: "do whatever is required; best design with and without r3; explore compression".**
  Strategy builds (pexp/pxto ×3) all routed; HW campaigns running. Fast-cut HW builds (dphls_fast, INIT+CHUNK+
  TBOUT=2+INST): r3 4×4 fall 107137 / fnoio 107139, bin 2×7 fall 107138 / fnoio 107140, r3 2×8 fall 107141,
  bin 4×3 fall 107142, r3 4×5 ii2 fall 107143 (ii2 projects ~60k: 20 blocks with the traceback share now larger
  but fixed cost gone). Subagents: fast host + campaigns (notes/fast/HW_RESULTS.md); compression / r3-like packing
  across DP-HLS kernels (notes/compression/RESULTS.md).
- **2026-10-14: fixed-cycle cuts on hardware, all 9 builds bit-exact.** Best r3 NB4×NK5 TB II=2 67.6k @146 MHz;
  best bin NB2×NK7 TB II=2 55.3k @172 MHz: +22 % (aln/J +31 %). II=1 like-for-like +11 %. Compression pass,
  affine liveness pruning (C-sim bit-exact, NB1 HW build 107241) and two-piece (stall fixed, bin/sep NB1 HW builds
  107257/107258) in progress. REPORT headline, §3c, §3d.
- **2026-10-16: REPORT.md brought up to date (audit 2026-10-15 applied, event-loop numbers, stock baselines).**
  New §0 headline per algorithm, best with r3 / best without / stock DP-HLS, event-loop same-session, sustained:
  global linear r3 20 blocks 67,915 aln/s (284.9 GCUPS, 3,029 aln/J) vs bin 14 blocks 55,847 (234.3, 2,316):
  +21.6 % (aln/J +30.8 %, above loaded idle +1.6 %); stock perpe 2 blocks 4,476 (18.8 GCUPS). Affine r3+LP 9
  16,983 / r3 8 16,327 / bin 7 14,303 / stock 1 block 1,598 (r3 +14.2 %, LP +4.0 % on top). Two-piece sep 5 II=2
  9,380 vs bin 4 8,255 (+13.6 %). Pre-cut chip-max re-measured +7.4 % (old-host +11 % was the most favourable
  replicate). Old-host per-CU-thread bias stated and marked fixed (§0a). New §0b stock baseline, §0c GCUPS table,
  §3a items renumbered 1–13 with audit B1/B2/B4/B5/B6/C1 added; §3c event-loop table; §3d rewritten to event-loop
  numbers. SW chip scale and L256 fast-cut marked "being built (2026-10-16)" (another session; results go to
  notes/local/CHIP_RESULTS.md and notes/fast/HW_RESULTS.md). Not committed.
- **2026-10-17 … 2026-10-20:** see REPORT §0.0 / NOVELTY §2.0 (2026-10-19 best-design table across seven
  algorithms; SWG host trim, 0/34,000 mismatches).
- **2026-11-01 … 11-02: EXECUTION_PLAN.md run (summary: notes/plan_runs/SUMMARY.md).** L2048 headline unchanged
  (r3 67,915 aln/s, 284.9 GCUPS): the chip is URAM-full and congestion-bound (P0), PE256 fails routing (P3).
  L256: multi-batch kernel calls (FAST_KB) remove the launch floor → **3.16M aln/s, 207.3 GCUPS at 48 blocks**
  (bin and r3 equal; +88 % over 1.68M), 64 blocks fail routing. Double buffering (FAST_DBUF) 1.65× per block but
  +48 % LUT → 2.64M at 32 blocks; closed. INTERMEDIATE_REPORT.md written. All runs bit-exact.
