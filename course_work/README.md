# course_work: curated copy of fpga_ternary_packing_genomics_project

Copied 2026-12-05 from `fpga_ternary_packing_genomics_project` (only tracked files; no bitstreams, checkpoints or
large datasets). Contents:

- **Everything below this header** is the project's curated `submission/` package: all design sources (`dphls*/`),
  host programs, build/run scripts, reference aligners, per-row card results and build records.
- `docs/`: the project's main write-ups: REPORT (full results and history), DESIGN, NOVELTY, PROGRESS,
  INTERMEDIATE_REPORT, COMPARISION_AND_FIXES_REPORT.
- `swg_short_latest/`: the newest SWG short-read line, which postdates the package:
  - `designs/swg_v4_ck*`;
  - `results/swg_v4_ckp_*`: card logs, JSON and build reports. Files over 1 MB and bitstreams were left out.
  - **1,053.7 GCUPS** at 2/−3/−2/−1 and **1,012.8 GCUPS** at BWA-MEM 1/−4/−6/−1, compiled-in scoring, exact.

---

# Full-traceback sequence alignment on an AMD Alveo U50

This package contains the source code, build and run scripts, and measured results for FPGA accelerators that align
DNA sequence pairs with **full traceback**: the complete alignment path, not just the score. Every result is
**bit-exact** against a software reference. The accelerators are written in Vitis HLS (C++) and start from the
DP-HLS framework. The stock DP-HLS kernels are included as the baseline.

Headline results (kernel throughput, one U50, run-time scoring). Full tables, the fixed-scoring table and caveats are
in **[RESULTS.md](RESULTS.md)**.

| | Long reads (2048 bp) | Short reads (256 bp) |
|---|---|---|
| **NW** (global alignment, linear gap) | **1,867.4 GCUPS** (445 k aln/s) | **2,968.1 GCUPS** (45.3 M aln/s) |
| **SWG** (local alignment, affine gap) | **459.9 GCUPS** (110 k aln/s) | **591.8 GCUPS** (9.0 M aln/s) |

With the scoring compiled in, SWG short reaches **831.6 GCUPS** and SWG long **458.3 GCUPS**, at a third better energy efficiency. Against stock DP-HLS on the same card, the
long-read designs run 67–99× faster.

---

## Folder map

```
README.md            this file
RESULTS.md           all measured numbers, how they were measured, caveats
dphls/               stock DP-HLS (the baseline we started from)
dphls_*/             our accelerator designs (one folder per design, table below)
host/                host programs (C++/XRT): load pairs, run kernels, check every result
scripts/             build, link and run scripts, plus Vivado hooks in scripts/tcl/
notes/<topic>/       design-specific build, test and card-run scripts (kept at their original paths so
                     the scripts' internal references keep working; there are no notes in these folders)
tools/               software reference aligners (the "oracles") and small models
results/<row>/       measured outputs per reported row: one JSON per card run, card logs, power traces
builds/<name>/       build records per reported bitstream: exact compile flags, link config, clock and
                     timing summary, utilisation
```

### Design folders

Every design folder has the same layout as DP-HLS: `include/` (headers), `src/` (kernel top and fill and traceback
code), `kernels/` (algorithm-specific cell code), `tb/` (C-simulation testbench) and `tests/` (unit tests and
generators). Features are switched on with `-D` flags. The exact flag set for every reported bitstream is in
`builds/<name>/build_params.txt`.

| Folder | Algorithm / length | Used for | What it adds |
|---|---|---|---|
| `dphls` | all | stock baseline | DP-HLS as published, with per-PE traceback banks |
| `dphls_lclk` | NW, 2048 bp | **NW long** | Difference-score cells, 2 cells per PE per cycle, radix-3 packed traceback in URAM, chasing traceback store (traceback overlaps fill), DEC3 traceback decider, fixed-cycle cuts, call batching |
| `dphls_sg_dec3` | semi-global, 2048 bp | side row | The NW-long stack with a semi-global last-row tap |
| `dphls_ga_ms2_s2` | global affine, 2048 bp | side row | Affine difference cells, relocated binary/radix-3 store, banked sidecar, merged strips |
| `dphls_swg_ms_clk` | SWG, 2048 bp | **SWG long** | Affine chase design, merged strips (one fill loop over all 256-wide strips), flat fill cell, banked sidecar, plus a clock round: score look-ahead, registered reduction, tracker reset, query control and decider edges |
| `dphls_short4_clk` | NW, 256 bp | **NW short** | Short-read engine: query held on chip, pairs streamed back to back, free-running fill and two windowed traceback walkers per engine, per-engine result merge, wide output port; clock fixes (look-ahead, staged walkers, reset ties) |
| `dphls_short4_io` | NW, 256 bp | end-to-end row | `dphls_short4_clk` with 2-bit packed input bases and packed path output (≈ 4× fewer PCIe bytes) |
| `dphls_short150_clk` | NW, 150 bp | side row | The NW-short engine sized for 150-bp reads (160 PEs, 48 engines) |
| `dphls_swg_pe_s3` | SWG, 256 bp | **SWG short** | Short-read SWG engine with a C-slow cell (two interleaved pair streams per engine), 5-bit lean cell, and the NW-short I/O and clock fixes |
| `dphls_swg_short150` | SWG, 150 bp | side row | The SWG short engine sized for 150 bp |
| `dphls_swg_ms_fix` | SWG, 2048 bp | **fixed-scoring row** | The SWG-long merged-strips design with compile-time scoring (`-DSWG_FIXED_SC`): constant scoring, exact-range score fields, 25 % fewer LUTs per compute unit |
| `dphls_swg_fix` | SWG, 256 bp | **fixed-scoring row** | Compile-time scoring (`-DSWG_FIXED_SC -DSWG_FM/FX/FO/FE`): score fields narrowed to the exact range, so 12 engines fit instead of 8 |

### Host programs (`host/`)

Each card run uses one host binary, built by the matching `scripts/build_host_*.sh` (or
`notes/<topic>/build_host_*.sh`). The binary names below are what the card scripts expect under `host/bin/`.

| Host source | Used by | Build script → binary |
|---|---|---|
| `host_gl_fast_evloop.cpp` | NW long, NW short, semi-global, 150-bp NW | `scripts/build_host_gl_evloop_kb.sh 8 256` → `host_gl_fast_evloop_kb_nb8_L256`; `scripts/build_host_gl_evloop_kb_lt.sh 4 2048` → `host_gl_fast_evloop_kb_nb4_L2048_lt` |
| `host_gl_io_evloop.cpp` | packed-I/O NW short | `scripts/build_host_gl_io.sh 8 256 1 1` → `host_gl_io_evloop_nb8_L256_pk11` |
| `host_kern_lp_overlap_idle_kb.cpp` | SWG long, global affine, fixed-scoring SWG long | `scripts/build_host_kern_lp_overlap_idle_kb.sh 2 2048`; fixed: `notes/swg_lfix/build_host_lfix.sh 2 2048 2 -3 -2 -1` |
| `host_la_evloop_short.cpp` | SWG short, SWG 150 bp, fixed-scoring SWG | `notes/swg_short/build_host_swgs.sh 2 256`; fixed: `notes/swg_fix/build_host_swgfix.sh 4 256 2 -3 -2 -1` (BWA-MEM: `... 2 256 1 -4 -6 -1`) |

All hosts use an event loop with many kernel calls in flight. They time the kernel window, then read back and check
every output against the oracle. Fixed-scoring hosts refuse any scoring other than the compiled one.

### Software references (`tools/`)

`nw_ref.cpp` / `nw_ref.py`, `swg_ref.py`, `affine_ref.py`, `semiglobal_ref.py`, `sw_ref.py`: independent
implementations of each alignment. They produce the expected path and end cell for every test pair. The remaining
files are throughput and memory models used during design.

---

## Building and running

**Environment.**
- AMD Vitis / Vivado 2025.1 and XRT 2.14.
- Platform `xilinx_u50_gen3x16_xdma_5_202210_1`.
- A SLURM cluster for compiles (`scripts/submit.sh` wraps each job).
- The scripts hold the repository path in a `REPO=...` line; change it to your checkout.

**Build a bitstream.** Two steps; both run as batch jobs.

1. **HLS compile and save the kernel object (`.xo`).**
   - Long reads: `scripts/build_hw_wf4_stash.sh hls <PE> <NB> <NK> <LEN> <bin|r3> <-D flags>`
   - Short reads: `notes/short/build_hw_short_stash.sh` or `notes/swg_short/build_hw_swgs_stash.sh`
   - Set `DPHLS=<design folder>` and `TAG=<suffix>` in the environment.
2. **Link to a bitstream.** `scripts/link_xo.sh`, with these environment settings:
   - `NAME`, `XO`, `NK` (number of compute units).
   - Optional placement controls: `LINK_SLR` (pin CUs to SLRs), `RW_PBLOCK_TCL` (floorplan, or the clock hook
     `scripts/tcl/kclk_3p0.tcl`), `RW_PLACE_DIR`, `STOP_AT=place` (placement check only).
   - `VPP_EXTRA`, for example post-route physical optimisation.
   - `scripts/link_worker.sh` runs queued links back to back inside one cluster allocation.

`builds/<name>/build_params.txt` lists the exact `-D` flags, PE/NB/NK/length and link options of each reported
bitstream. `builds/<name>/link.cfg` shows the HBM and SLR mapping.

**Clock stamp.** For a chip retimed with the 3.0 ns hook, `scripts/restamp_up.sh <build> <MHz>` raises the
bitstream's clock to the timing-signed value. It refuses anything above the signed clock or off the card's 5 MHz
steps.

**Run on the card.** Each row's campaign script runs the throughput, exactness, edge-case and power sets:

| Row | Card script |
|---|---|
| NW long | `scripts/wf4_card.sh <build> host/bin/host_gl_fast_evloop_kb_nb4_L2048_lt` |
| NW short | `notes/nws_clk/nk5_card.sh <build>` (balanced headline row, then `notes/short4/short4_card.sh`) |
| SWG long | `notes/swg_chase/card_run.sh <build>` |
| SWG short | `notes/swg_short3/swgs3_card.sh <build>` |
| Fixed-scoring SWG short | `notes/swg_fix/swgfix_card.sh <build>` |
| Fixed-scoring SWG long | `notes/swg_lfix/card_run.sh <build>` |
| Semi-global | `notes/sg_diff/sg_card.sh <build>` |
| Global affine | `notes/ga_chase/card_run.sh <build>` |
| 150 bp | `notes/short150/nw150_card.sh`, `notes/short150/swg150_card.sh` |
| Packed I/O | `notes/pcie_io/card_io.sh <build>` |

`notes/reloc/card_wait_then.sh` serialises card access.

**C simulation and co-simulation.** Each design has csim / cosim drivers next to its card scripts, for example
`notes/nws_clk/csim_all.sh`, `notes/nws_clk/cosim_s4.sh`, `notes/swg_short/csim_swgs.sh`,
`notes/short150/csim_all.sh` and `notes/swg_fix/csim_all.sh`. They compile the design's testbench at several sizes
and scorings and compare against the oracles.

---

## Outputs

**Results** (`results/<row>/`). One JSON per card run, named `<build>__<set>_n<pairs>_s<seed>_<tag>.json`. Key fields:
- `aligns_per_s_kernel`: the reported throughput.
- `aligns_per_s_e2e`: including PCIe; `*_pipe` is the overlapped version.
- `mismatches`: against the oracle.
- `verify_bad`: every-pass check.
- `power_w_mean`, `sustain_aligns_per_s`: sustained power row.
- `kb`: pairs per call.

Card logs (`card_*.log`, `*.out`) show each step, the card's clock (DATA_CLK) and the exactness verdict per set.
`stock_dphls_baseline/` holds the stock DP-HLS measurements.

**Build records** (`builds/<name>/`):
- `build_params.txt`: flags and link options.
- `*.xclbin.info`: clocks and memory topology of the bitstream.
- `impl/autofreq.txt`: timing-signed clock.
- `impl/prescale_timing_summary_routed_summary.rpt`: routed timing summary.
- `impl/kernel_hier_util_routed.rpt`: resource use per compute unit.

**Alignment output format.** Per pair, the kernel writes its traceback path codes and end coordinates. The host
decodes them into the path and end cell that are compared with the oracle (`host/*.cpp`, the `parsed()` and check
functions).
