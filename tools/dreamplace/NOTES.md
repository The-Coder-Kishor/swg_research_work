# DREAMPlaceFPGA on the U50 CU (feasibility, 2026-12-03)

Goal: can DREAMPlaceFPGA (rachelselinar/DREAMPlaceFPGA@main, analytical placer, UltraScale+ through the FPGA
Interchange Format) place our real CU, and does that raise the clock vs Vivado's own placement?

## Install (CPU-only)
- Source: `~/tools/DREAMPlaceFPGA` (codeload tarball of main + submodule tarballs; `git clone` ran at ~100 KB/s).
- Env: `~/tools/dpf_env` (conda-forge python 3.7, boost 1.74; pip torch 1.8.1+cpu, pycapnp 1.3.0),
  `~/tools/dpf_deps` (capnproto 1.0.2 static, built with `_GLIBCXX_USE_CXX11_ABI=0` to match the torch wheel;
  cmake 3.27 from pip: conda's cmake 4.x rejects Limbo/lemon and compute nodes have no system cmake).
- Build: `sbatch slurm/dreamplace_build.sh` (idempotent). Size: source+build 0.7 GB, env 1.5 GB, deps 0.1 GB,
  work files (device files, netlists, results) 0.4 GB: ~2.7 GB total.
- Upstream fixes needed to run at all:
  - `dreamplacefpga/ops/timing/CMakeLists.txt` is missing upstream, so `timer_cpp` is never built and
    `Placer.py` fails on import. Added (copy in `tools/dreamplace/timing_CMakeLists.txt`) + `add_subdirectory(timing)`.
  - capnp link dirs are not passed (`-lkj`, `-lcapnp` not found): `-DCMAKE_{SHARED,MODULE}_LINKER_FLAGS=-L$DEPS/lib`.
  - GNL flow needs `"enable_site_routing": 1`; without it the .phys has no intra-site routing and Vivado sees
    2950 of 4738 nets as load-less (only 1 routable net).

## Benchmark check (bundled GNL design gnl_2_4_3_1.3, xcvu3p)
- Device file: `rw_if.py device xcvu3p-ffvc1517-1-e` (RapidWright 2025.1.3, 4 min, 40 GB RSS, 355 MB file).
- `DPF_JSON=tools/dreamplace/gnl_2_4_3_1_xcvu3p_cpu.json sbatch slurm/dreamplace_place.sh`:
  GP + LG 57 s on 16 CPU threads (520 iterations), IF writer 10 s.
- `.phys` -> DCP with RapidWright `PhysicalNetlistToDcp --out_of_context`, then Vivado `route_design`:
  4842/4842 cells placed, 3629/3629 routable nets fully routed, 0 routing errors, route 19 s. (GNL has no
  clocks, so there is no WNS.) => the install works end to end on the designs it was written for.

## Our CU (out/ooc/swg_v4_qc_nb4_v2.6/routed.dcp, xcu50)
`rw_if.py netlist` (flattened IF netlist + audit, `~/tools/dpf_work/cu/audit.txt`): 295,643 leaf cells.

| accepted by stock DREAMPlaceFPGA | count | NOT accepted | count |
|---|---|---|---|
| FDRE | 141,010 | FDSE | 15,638 |
| LUT1-6 | 125,021 | SRL16E | 5,541 |
| DSP48E2 | 512 | SRLC32E | 5,094 |
| RAMB36E2 / RAMB18E2 | 272 / 2 | MUXF7 / MUXF8 | 1,464 / 64 |
| LUTRAM (RAM32X1S, RAM32M16, RAM32M) | 561, **mis-classed as BRAM** | CARRY8 | 458 (258 chain links) |

No DSP or BRAM cascades in this CU (0 PCOUT/ACOUT/BCOUT/CAS nets), no URAM.

**Stock blocker (exact):** `PlaceDB::add_bookshelf_node()` (place_io/src/PlaceDB.cpp) knows only the ISPD'16/GNL
library: `FDRE`, `LUT1-6`, `*DSP*`, `*RAM*`, `*BUF*`. The other 28,259 cells (9.6 %) are dropped with
"Unknown type component"; the first net touching one then hits `kERROR ... not specified in .nodes file` and
`m_LibCellName2Index.at("")` throws. Any `*RAM*` name (all 561 LUTRAMs) is put on a RAMB36 site. The packer /
legalizer has no SLICEM-only rule (SRL/LUTRAM), no carry-chain macro, no MUXF7/F8 adjacency and no FDSE/FDCE,
and `IFWriter.Map_bel()` can only write LUT / FDRE / BUFG / OBUF / RAMB36E2 BELs. So a legal .phys for this design
cannot be produced without implementing UltraScale+ slice packing in the placer.
Two more part-specific problems on xcu50:
- `DeviceResourcesWriter` with the routing graph fails for xcu50 (`Too many words to allocate: 359813322`, the
  capnp-java segment limit). Fixed with `--skip-routing` (10 MB file); the C++ reader only needs tiles/sites,
  but the python IF writer (needed for `.phys`) would want the full file.
- `PlaceDB.get_io_sites()` hard-codes xcvu3p IOB "odd points" on a 2nd IOB column -> IndexError on xcu50.
  Guarded (`tools/dreamplace/placedb_py_iocols.patch`).

**Workaround used to still get a WNS number:** `tools/dreamplace/placedb_proxy_types.patch` classifies
FDSE/FDCE/FDPE as FF and SRL/LUTRAM/MUXF/CARRY8 as LUT6-sized LUTs (resource class only; the original type is kept).
With it DREAMPlaceFPGA places the whole CU (295k cells) on xcu50 in 278 s CPU (GP 676 it. ~0.11 s each, LG 58 s,
13 GB RSS). The result is used two ways, both routed with default `place_design`/`route_design`, no phys_opt
(`tools/dreamplace/pr_cu.tcl`), against a control that unplaces and re-places the same DCP with Vivado only:
- `dpf`: the 786 RAMB/DSP sites from DREAMPlaceFPGA fixed, Vivado places all soft logic.
- `dpfall`: plus every LUT/FDRE at DREAMPlaceFPGA's site/BEL (unfixed); Vivado places the rest.

Results (CU, 2.6 ns target, default `place_design` + `route_design`, no phys_opt, 4 threads; same DCP, unplaced first):

| run | hard blocks | soft logic | WNS (ns) | TNS (ns) / failing EP | place s | route s | total s |
|---|---|---|---|---|---|---|---|
| `vivado` (control) | Vivado | Vivado | **-0.073** | -0.381 / 13 | 808 | 564 | 1469 |
| `dpf` | DREAMPlaceFPGA (786 fixed) | Vivado | **-0.118** | -1.902 / 82 | 869 | 800 | 1879 |
| `dpfall` | DREAMPlaceFPGA | DREAMPlaceFPGA for 255.6k LUT/FDRE (4.4k = 1.7 % rejected by `place_cell`), Vivado for the rest | n/a: `place_design` still in placement after 88 min (control: 13.5 min), stopped (job 146016) | | >5300 | | |

`dpfall` note: `place_cell` of the 255.6k cells took 13 min; Vivado then had to fit the 28k SRL/LUTRAM/CARRY8/MUXF/FDSE
cells into a region DREAMPlaceFPGA had packed at target density 1.0 with no SLICEM or carry-chain awareness, and its
placer made no visible progress (no new congestion snapshots after the first 3 min).
(+ DREAMPlaceFPGA itself: 278 s CPU for GP+LG of the CU. For reference the HLS export flow's own impl run of
this DCP had WNS -0.178 with its default strategy.) All three keep the CU in SLR0 with no SLR crossings and no
congestion window above level 5, so the difference is placement quality, not routability.

## Verdict
Not worth integrating into the full-chip flow.
- Stock DREAMPlaceFPGA cannot read the CU at all (UltraScale+ slice primitives missing; LUTRAM as BRAM), and the
  full chip adds what it lacks even more: 2 SLRs/Laguna, HBM/URAM columns, the Vitis static shell region
  (pblocks / fixed platform logic it cannot see), and xcu50-specific IO hard-coding.
- With the proxy patch the analytical placement is fast but wirelength-only (no timing model for xcu50: the
  bundled timing data is the ISPD'16 simplified UltraScale) and its BRAM/DSP locations made the post-route WNS worse
  (-0.118 vs -0.073 ns) and routing 40 % slower than Vivado's own choice.
- Getting a *legal* full placement out (`.phys`) would mean implementing SLICEM rules, carry chains, MUXF7/8,
  FDSE/control sets in its packer and IF writer: a research project, not a flow step.
- If anything here is reusable, it is the measurement harness: `pr_cu.tcl` (control vs fixed hard blocks on the CU
  OOC DCP) can score the parent's Vivado-Tcl hard-block placer the same way.

## Files
- `tools/dreamplace/rw_if.py` RapidWright <-> IF (device / flat netlist + audit / phys2dcp).
- `tools/dreamplace/dpf_export.py` DREAMPlaceFPGA .pl -> site names (dpf_sites.txt, dpf_loc.tcl).
- `tools/dreamplace/pr_cu.tcl` Vivado re-place/route of the CU (modes vivado / dpf / dpfall); `route_gnl.tcl`.
- `tools/dreamplace/*.json` DREAMPlaceFPGA configs; `*.patch` local patches to the DREAMPlaceFPGA tree.
- `slurm/dreamplace_build.sh`, `slurm/dreamplace_rw.sh`, `slurm/dreamplace_place.sh`.
- Results: `out/dreamplace/cu_{vivado,dpf,dpfall}/` (result.txt, timing_summary.rpt, routed.dcp).
