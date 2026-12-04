# swg_research_work: Smith-Waterman-Gotoh with traceback on the Alveo U50

Local affine alignment (SWG) with full traceback for 256 bp reads, on one U50. These are the best designs from
`fpga_ternary_packing_genomics_project`, put together with one SLURM pipeline (build server) and one run
script (card server).

| preset | design | engines (NB×NK) | status | GCUPS |
|---|---|---|---|---|
| **`v4_qr`** | `designs/swg_v4_qr`: difference cell, carry adds in DSPs, registered query shift ([report](reports/U50_v4_qr_2026-12-01.md)) | 16 (4×4) | **measured** 2026-12-01, 237.3 MHz, EXACT on all 5 card test sets | **944.6** |
| `proven` | `designs/swg_short3cs_a`: C-slow cell, free-running fill and walker (hls::task) | 8 (2×4) | **measured** 2026-11-20, 264 MHz, exact on 17/17 card runs | **523.0** |
| `v2_12` | `designs/swg_v2`: lean cell (~57 FF/PE instead of ~267), same walker and I/O | 12 (4×3) | gate 0 model exact on 9,000 pairs; **never compiled** | est. 740–781 |
| `v2_16` | swg_v2, CUs split across SLR0 and SLR1 | 16 (4×4) | depends on the OOC result | est. ~1,000 |
| `tcups` | swg_v2 | 24 (4×6) | 1.5 TCUPS target | target 1,500 |

GCUPS = kernel alignments/s × 256² / 10⁹, on full-length pairs, with fill + traceback included.

### What 1.5 TCUPS needs
At 264 MHz, 1,500 GCUPS ÷ (256 PEs × 0.264 GHz × 0.963) ≈ **23 engines**. On ~440k usable LUTs that means
**≤ ~19k LUT per engine**. The current estimate for swg_v2 is ~35k per engine (~13 engines). So `tcups` routes only if
the one-CU OOC shows a much smaller engine than estimated. The next levers, from the design notes, are:
- a score-only fill with a separate banded traceback engine,
- adds mapped to DSPs,
- 2-row PEs.

**Run `ooc` first.** It prints the LUT per engine, the number of engines that fit, and the projected GCUPS. Then
choose the preset, or set `NK_OVERRIDE`.

## Build server (SLURM, Vitis 2025.1)
```bash
git clone <this repo> && cd swg_research_work
vi config.sh                                  # CLUSTER block: partition, excluded nodes, scratch, toolchain()
bash slurm/submit.sh tcups ooc                # 1-3 h: real LUT/engine + Fmax  -> out/ooc/*/summary.txt
bash slurm/submit.sh tcups csim               # C sim vs tools/swg_ref.py      -> CSIM_PASS / CSIM_FAIL in logs/
bash slurm/submit.sh tcups csynth             # HLS report only               -> out/csynth/<build>/
bash slurm/submit.sh tcups build              # 6-12 h chip                    -> builds/<build>/, dist/<build>.tar.gz
bash slurm/submit.sh tcups all                # csim + csynth + ooc now, build after csim passes
NK_OVERRIDE=5 bash slurm/submit.sh v2_16 build   # any preset with a different CU count
```
`proven` reproduces the 523 GCUPS chip, `v4_qr` the 944.6 GCUPS one. Chip builds use Vitis 2025.1 with a patched
copy of the U50 platform (`tools/make_u50_platform_2025.sh`, made automatically: 2025.1 cannot decrypt the stock
platform's 2019.1-encrypted `clk_metadata_adapter`, a plain wire) and put the m_axi buffers in URAM
(`tcl/hls_pre_chip.tcl`), see the report. On this cluster the card is in node08: `bash run/card_run.sh <build>`. Each script can also run directly with `PRESET=<p> bash slurm/<x>.sh`.
csim needs `python3` with `numpy` and `numba`.

## Card server (after the build)
```bash
scp build:swg_research_work/dist/<build>.tar.gz . && tar xzf <build>.tar.gz
bash <build>/run_perf.sh                      # compiles the host against local XRT, checks exactness, measures
# or, from a checkout that shares builds/:   bash run/run_perf.sh <build>
QUICK=1 POWER=1 N=200000 REPS=11 bash <build>/run_perf.sh
```
The script prints one line per run: EXACT/FAIL, alignments/s, GCUPS and TCUPS (plus watts with `POWER=1`). JSON
results go to `<build>/run/*.json`. Any mismatch or drop flag (negative `tb_i`) shows as FAIL. Do not quote a
throughput from a run that is not EXACT.

## Layout
- `designs/<d>/`: HLS trees (`src/short_top.cpp` is the top; `NOTES.md` explains the design)
- `csim/list_<d>.txt`: csim gate lists. Base runs must be exact; `*mut*` runs are seeded bugs that must fail.
- `tools/swg_ref.py`: bit-exact reference (gen / oracle / compare)
- `host/`: XRT event-loop host
- `tcl/`: post-route report hook, chip-build HLS options
<<<<<<< HEAD
- `reports/`: write-ups of on-device results; `results/card/<build>/`: card measurements (JSON, compare verdicts), build reports and logs (bitstreams and generated data stay out of git, see `.gitignore`)
=======
- `reports/`: write-ups of on-device results; `results/card/<build>/`: the raw card results, build reports and logs
>>>>>>> 553b5371270cdfc21509ad20d33ab1e453ecd74a
- `slurm/`, `run/`: the pipeline scripts
