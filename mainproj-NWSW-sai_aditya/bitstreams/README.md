# Bitstreams (xclbin) for the Alveo U50

All three target `xilinx_u50_gen3x16_xdma_5_202210_1` and were run on the card with the XRT host in `SW/host/` or `NW/host/`. Rates are for a batch of 260,000 pairs of about 200 x 200 bases (10.4e9 cells), 40 batches per run, best of 3 runs; every output below was compared with the C reference (`checkbinx`: 0 score, 0 path, 0 tag mismatches).

| File | Design | Arrays x PEs | Clock | Kernel only | Overlapped end to end | md5 |
|---|---|---|---|---|---|---|
| `NW_134x50_350MHz_2210GCUPS.xclbin` | NW (global, affine, traceback) | 134 x 50 | 350 MHz | 2,309 GCUPS | 2,211 GCUPS | `27a3df582a7e47096877bf6c1ae4ebb0` |
| `SW_140x25_333MHz_1096GCUPS_collector.xclbin` | SW (local, affine, traceback), pipelined result collector | 140 x 25 | 333 MHz | 1,123.1 GCUPS | 1,096.5 GCUPS (1,102.8 with 520,000 pairs per run) | `9073bb49dcc0f7cee90b9dd2eb1cb48a` |
| `SW_140x25_333MHz_1019GCUPS_buildB.xclbin` | SW, first build over 1 TCUPS | 140 x 25 | 333 MHz | 1,045.4 GCUPS | 1,018.7 GCUPS | `725f0fd5e191ddd95efe40c53ad274b3` |

Records: `results/nw/card_2026-11-28_nw14.txt`, `results/sw/card_2026-11-28_verify.txt`, `results/sw/card_2026-11-27_sw13.txt`.

## Download

The three `.xclbin` files are not stored in git (about 50 MB each). Download them from the GitHub release: https://github.com/saiaditya14/mainproj-NW/releases/tag/v1.0 (private repository, so the release is visible to people who have access to the repo). The zip submitted with the report contains them in this folder. Check a download against the md5 in the table (`md5sum <file>`).

## Running one

The kernels are `nw_mm2s`, `nw_s2mm` and the compute kernel; the input must be packed with the matching host tool (`sw_host_tool genbin` for SW, `nw_host_tool genbin` for NW, which uses 256-bit beats), and the output is checked with `checkbinx`.

```
fpga-submit design.xclbin host_ov5 --input in.bin --input in.bin.meta -- design.xclbin inputs/in.bin out.bin 40 3 <R>
```

`NW/link/runnw14.sh` is the exact script used for the NW results above. The SW collector results come from the verification jobs with `SW/host/sw_xrt_host_multi.cpp` (`results/sw/card_2026-11-28_verify.txt`).

The SW collector build was placed and routed against a 345 MHz target and meets it (worst slack +0.008 ns, no failing endpoint); its board clock is 333 MHz, which leaves about +0.112 ns of slack. NW (+0.014 ns) and SW build B (+0.006 ns) also have no failing endpoint.
