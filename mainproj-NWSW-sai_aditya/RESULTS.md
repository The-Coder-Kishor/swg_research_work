# Results and verification of the final designs

Measured on the Alveo U50 on 2026-11-28 with the final bitstreams, plus simulation of the final RTL on the cluster. Raw logs: `results/nw/card_2026-11-28_verify*`, `results/sw/card_2026-11-28_verify*`.

Scope that was exercised: query 1 to 200, reference 1 to 256, match +2 / mismatch -1 / gap open 3 / extend 1, 2-bit DNA, up to 65,536 different pairs per batch (16-bit tag).

## 1. Correctness: every output equals the C reference

An output passes when, for every pair, the score, every operation of the path, the tag and the end cell equal the C reference (`checkbinx`).

| Check | Result |
|---|---|
| C reference self-tests (SW: 7,000 pairs against two independent implementations; NW: 7,000 pairs against exhaustive enumeration and an independent DP, `NW/test/nw_selftest.c`) | 0 mismatches |
| Simulation of the final RTL, 100 configurations, 204,624 pairs, 4 arrays and full size (SW 140, NW 134), plain and with input and output stalls | 0 score, 0 path, 0 tag mismatches |
| Card, NW: 7 sets, 14 outputs in total with SW (list below) | 0 score, 0 path, 0 tag mismatches, 0 tags with a wrong count |
| Card, SW: the same 7 sets, and a 520,000-pair batch | 0 score, 0 path, 0 tag mismatches, 0 tags with a wrong count |

The 7 sets on the card (each design): pairs of exactly 100 x 100, 150 x 150, 175 x 175 and 200 x 200 (65,000 unrelated pairs, the batch is the set four times, 260,000 pairs); mixed query 100 to 200 (65,000 mutated pairs); the edge grid (38,672 pairs: m in 1, 2, 3, 24, 25, 26, 49, 50, 51, 100, 150, 199, 200 against n in 1, 2, 3, 24 to 27, 50, 100, 150, 200, 201, 255, 256, with identical, homopolymer, periodic, mutated and unrelated sequences, so it contains 1 x 1, 200 x 1, 1 x 256 and 200 x 256 and every stripe boundary); and 65,536 pairs with m from 1 to 99, which uses every tag from 0 to 65,535. The checker output is in `results/*/card_2026-11-28_verify_checkx.txt`.

## 2. Rates

Rates are billions of matrix cells per second (GCUPS, every cell of the m x n matrix counted), best of 3 runs of 40 batches each. "Overlapped" is the end-to-end rate with the input and output transfer of every batch included. All 3 runs of every set are in the appendix.

### NW, 260,000 pairs per batch

| Pair length | Kernel only | Overlapped end to end |
|---|---|---|
| 100 x 100 | 697 | 654 |
| 150 x 150 | 1,672 | 1,580 |
| 175 x 175 | 2,023 | 1,593 |
| 200 x 200 | 2,313 | 2,204 |
| Mixed, query 100 to 200 | 1,598 | 1,352 |
| Quoted set (about 200 x 200, mutated) | 2,309 | 2,211 |

### SW, 260,000 pairs per batch

| Pair length | Kernel only | Overlapped end to end |
|---|---|---|
| 100 x 100 | 649 | 625 |
| 150 x 150 | 1,049 | 1,013 |
| 175 x 175 | 1,115 | 1,082 |
| 200 x 200 | 1,124 | 1,097 |
| Mixed, query 100 to 200 | 841 | 816 |
| Quoted set (about 200 x 200, mutated) | 1,123 | 1,097 |
| 200 x 200, 520,000 pairs per batch (output checked) | 1,128 | 1,104 |
| Quoted set, 520,000 pairs per batch | 1,127 | 1,103 |

### Batches that are small

The edge grid (38,672 pairs, 0.29e9 cells per batch) and the 65,536-pair short set (m up to 99, 0.29e9 cells per batch) are one copy per batch, so each batch is about 0.6 to 1 ms and launch time is a large part of it: NW 504 kernel only / 431 overlapped (edge), 317 / 288 (short); SW 396 / 346 (edge), 292 / 275 (short). Both designs are sized for pairs up to 200 x 256, and the rate on the 260,000-pair batches above is the one that applies to them.

## 3. Against the aims and the published results

| Aim or reference | Value | Our measurement | Ratio |
|---|---|---|---|
| Presentation aim: end to end above 500 GCUPS at lengths such as 100, 150, 175, 200 | 500 | NW 654 (100) to 2,204 (200); SW 625 (100) to 1,097 (200) | all above 500 |
| DP-HLS, global affine with traceback (estimate, 256 x 256) | about 187 GCUPS | NW 2,204 (200 x 200, end to end) | 11.8 x |
| First report, NW at 200 x 200 (86 arrays) | 602 kernel only / 523 overlapped | 2,313 / 2,204 | 3.8 x / 4.2 x |
| First report, NW mixed 100 to 200 | 453 / 408 | 1,598 / 1,352 | 3.5 x / 3.3 x |
| First report, NW at 100 x 100 | 333 / 197 | 697 / 654 | 2.1 x / 3.3 x |

Board power (SW, during a kernel-only loop at 1,123 GCUPS, `xbutil examine -r electrical`, three readings): 41.9 W, about 26.8 GCUPS per watt.

## 4. Not measured

- NW at m = 130 (the first report listed 434 / 334); the neighbouring lengths 100 and 150 are far above it.
- Only the last batch of each set is saved and checked on the card (260,000 records for the four-times sets); the 239 other batches of a run are not compared.
- The first report explained the loss on mixed lengths by the dispatcher waiting for the next unit. The final NW numbers (kernel only 1,598 against 1,672 at 150 x 150) show that this loss is now small; the remaining gap on the mixed set is between kernel only and overlapped. This was not investigated further.
- A rate for 200 x 256 pairs; correctness at 200 x 256 is checked (edge grid), the rate was not.

## 5. How these were produced

```
# sets (deterministic generators), packing, check
gen_nw_vec set.txt 65000 100 100 3 256 100            # m x m; mixed: 65000 100 200 1 256 0; edge: 0 0 0 5; short: 65536 1 99 0 256 0
nw_host_tool genbin 50 256 4 512 256 set.txt set.bin
nw_host_tool checkbinx 50 256 4 512 256 set.txt out.bin     # SW: sw_host_tool ... 25 256 8 512

# card (course runner), several sets in one job; last two numbers of a set: repeats R and output file
fpga-submit design.xclbin host_multi --input a.bin --input a.bin.meta --input b.bin --input b.bin.meta -- \
    design.xclbin 40 3 <power 0|1> inputs/a.bin 4 out_a.bin inputs/b.bin 4 out_b.bin
```

The host is `NW/host/nw_xrt_host_multi.cpp` (`SW/host/sw_xrt_host_multi.cpp` is the same source); it measures exactly as `nw_xrt_host_ov5.cpp` did for the earlier results. A job returns at most about 70 MB of output (128 bytes per pair, so two 260,000-pair sets per job). The simulation runs use `SW/sim/run_sim.sh` and `NW/sim/run_sim.sh` with `NPMAX` set to the number of pairs to check, `NBRAM=8` (SW) or `6` (NW) and `NA=140` or `134` for the full size.

## Appendix: all three runs of every set (range of the 3 runs, GCUPS)

| Set | NW kernel only | NW overlapped | SW kernel only | SW overlapped |
|---|---|---|---|---|
| 100 x 100 | 696 - 697 | 652 - 654 | 648 - 649 | 623 - 625 |
| 150 x 150 | 1,668 - 1,672 | 1,576 - 1,580 | 1,048 - 1,049 | 1,013 |
| 175 x 175 | 2,020 - 2,023 | 1,456 - 1,593 | 1,114 - 1,115 | 1,081 - 1,082 |
| 200 x 200 | 2,308 - 2,313 | 2,201 - 2,204 | 1,123 - 1,124 | 1,096 - 1,097 |
| Mixed 100 to 200 | 1,597 - 1,598 | 1,237 - 1,352 | 840 - 841 | 815 - 816 |
| Quoted set, re-measured today | 2,307 - 2,309 | 2,200 - 2,203 | 1,122 - 1,123 | 1,096 - 1,097 |
| Quoted set, earlier NW runs | 2,307 | 2,209 - 2,211 | -- | -- |
| Edge grid (one copy per batch) | 498 - 504 | 424 - 431 | 392 - 396 | 335 - 346 |
| Short set, m 1 to 99 (one copy per batch) | 316 - 317 | 286 - 288 | 290 - 292 | 231 - 275 |
| 520,000 pairs per batch: 200 x 200, 8 times | -- | -- | 1,127 - 1,128 | 1,104 |
| 520,000 pairs per batch: quoted set, 2 times | -- | -- | 1,127 | 1,103 |

For NW the overlapped rate at 175 x 175 and on the mixed set varies from run to run; kernel only does not.

## Bitstreams tested

| | Bitstream | Arrays x PEs | Clock | md5 |
|---|---|---|---|---|
| NW (global, affine, full traceback) | `NW_134x50_350MHz_2210GCUPS.xclbin` | 134 x 50 | 350 MHz | `27a3df582a7e47096877bf6c1ae4ebb0` |
| SW (local, affine, full traceback) | `SW_140x25_333MHz_1096GCUPS_collector.xclbin` | 140 x 25 | 333 MHz | `9073bb49dcc0f7cee90b9dd2eb1cb48a` |
| SW build B (first build over 1 TCUPS, 140 x 25) | `SW_140x25_333MHz_1019GCUPS_buildB.xclbin` | 140 x 25 | 333 MHz | `725f0fd5e191ddd95efe40c53ad274b3` |

SW build B was first measured on 2026-11-27 (1,045.4 GCUPS kernel only, 1,018.7 overlapped; `results/sw/card_2026-11-27_sw13.txt`) and re-run on the same seven test sets on 2026-11-28 (`results/sw/card_2026-11-28_verify_buildB_checkx.txt`): all outputs equal the C reference. Overlapped best of 3: 254 GCUPS at 100 x 100, 528 at 150 x 150, 671 at 175 x 175, 1,005 at 200 x 200, 540 mixed, 1,023 on the quoted set (it has the original result collector, so short pairs are slow); board power 41.8 W.

The SW collector build was placed and routed against a 345 MHz target (period 2.899 ns) and meets it: worst slack +0.008 ns, no failing endpoint (0 of 1,650,864). Its board clock is 333 MHz (period 3.003 ns), so the slack at the board clock is about +0.112 ns (derived). Routed, it uses 106,012 CLBs (97.40%), 561,795 LUTs (64.52%), 661,033 registers (37.96%), 318.5 block RAM tiles and 268 URAM. The NW build has +0.014 ns, SW build B +0.006 ns, both with no failing endpoint.

## Possible next step

The SW collector build meets 345 MHz in Vivado's estimate, and the bitstream runs the board clock at 333 MHz. Raising the board clock to 345 MHz would add about 3.5% (SW about 1,163 GCUPS kernel only and about 1,135 end to end, derived). This was not tried.
