# SW (Smith-Waterman-Gotoh, affine, full traceback): final design

Collector build of 2026-11-28 (job 142858): 140 arrays of 25 PEs (132 URAM + 8 BRAM traceback memory), kernel clock 333 MHz, placed and routed against a 345 MHz target (worst slack +0.008 ns there, no failing endpoint; about +0.112 ns at the 333 MHz clock).
Card result: 1,123.1 GCUPS kernel only, 1,096.5 GCUPS overlapped end to end (260,000 pairs per run), 1,102.8 with 520,000 pairs per run (1,127.5 and 1,104.2 on a 200 x 200 set); the outputs of the seven test sets (up to 260,004 records each) and of the 520,000-pair 200 x 200 batch pass `checkbinx` (0 mismatches). Details: `results/sw/card_2026-11-28_verify.txt`; story: `report/changes_sw.pdf`; tests and profile: `report/test_and_profile.pdf`.
Build B of 2026-11-27 (1,045.4 / 1,018.7 GCUPS) differs only in `sw_top.v`, `sw_axis.v`, the link scripts and the movers; its copies are in `scratch/sw_uram/build_B_sources/` and `scratch/sw_uram/link_build_B/`.

- `rtl/`: exactly the files the build used (`sw_pe.v` from the extract_reset version, `sw_top.v` and `sw_axis.v` with the pipelined result collector, the rest from the packed-input version `rtl_v12`; checked by checksum against the cluster build directory).
- `sim/`: `tb_sw_top.v`, `run_sim.sh`, `run_all.sh`, `run_hstall.sh`, `run_sw.sh`. Run from `SW/sim/`: the script reads the RTL from `../rtl` and the vectors from `../test`, and creates its run folder in `SW/sim/`.
- `host/`: `sw_host.h` (packing), `sw_host_tool.c` (genbin / checkbin / checkbinx), `sw_xrt_host_ov5.cpp` (the host of the earlier card results), `sw_xrt_host_multi.cpp` (several sets per job, used for the final verification).
- `link/`: `job_c2.sh` (140 arrays, the final build: board clock 333 MHz, place and route target 345 MHz through `KMUL=69 KDIV=20` in `kclk.tcl`), `job_c1.sh` (same with a 340 MHz target), `job_b.sh` (140 arrays, build B of 2026-11-27), `job_a.sh` (136 arrays, build A of 2026-11-27), `sw_job.sh`, `kclk.tcl`, `pblk.tcl`, `post_route.tcl`, `link.cfg` (input on HBM[0:1], output on HBM[2:3]), `run14.sh` and `run14b.sh` (card runs of the earlier collector bitstream `x333_a140_c`, replaced by the final build).
- `mover/`: the HLS movers of the final build (`movers_mm2s128_o32.cpp` input and `movers_s2mm_o32.cpp` output: bursts of 64, 32 in flight); the earlier ones (`movers_lean.cpp`, bursts of 16, 4 in flight) are kept next to them.
- `test/`: `gen_sw_vec.c` (vector generator, golden = the C reference in `sw_core.h`), `make_vectors.sh` (regenerates `v_small`, `v_mix`, `v_200` and the edge set exactly), `sw_selftest.c` (checks the C reference against brute force), `v_small.txt` (60 pairs, the only stored set).
- `synth/`: out-of-context synthesis scripts.


## How to use and test it

What the design accepts: local alignment (affine gap, full traceback); query length m from 1 to 200 and reference length n from 1 to 256; bases A, C, G, T (2 bits); match +2, mismatch -1, gap open 3 (first base of a gap), gap extend 1; one result per pair: tag, score, path (M / E / F operations) and end cell. The tag has 16 bits, so one batch holds at most 65,536 different pairs (it may repeat the same set, as the card runs did). A pair outside the length limits is skipped by the packer (`genbin: X of Y pairs fit`). Results may return in any order; the checker matches them by tag.

**1. Make a test set.** The generator writes a vector file with the answer from the C reference (`test/sw_core.h`); the same command always writes the same file.

```
cd SW/test && ./make_vectors.sh                 # v_small, v_mix, v_200, v_edge (38,672 pairs, 16 MB)
gcc -O2 -o gen_sw gen_sw_vec.c
./gen_sw my_set.txt <pairs> <m low> <m high> <mode> <n max> <fixed n>
```

Modes: 0 mixed kinds, 1 mutated copies, 3 unrelated sequences, 4 a mutated core inside random flanks, 5 the edge grid (ignores the other arguments). Examples: `./gen_sw t.txt 65000 150 150 3 256 150` (65,000 unrelated pairs of exactly 150 x 150), `./gen_sw t.txt 65000 100 200 1 256 0` (mutated pairs, query 100 to 200). A hand-written case needs its golden answer: call `sw_align()` as the generator does. File format: a first line with the number of pairs, then per pair the lines `m n`, query codes (A 0, C 1, G 2, T 3), reference codes, score, number of operations, the operations (0 match or mismatch, 1 gap in one sequence, 2 gap in the other), and the end cell `i j`.

**2. Simulate (Vivado xsim).**

```
cd SW/sim && NA=4 NPMAX=400 ./run_sim.sh uram v_mix.txt            # 4 arrays, check the first 400 pairs of the set
NA=140 NBRAM=8 NPMAX=128 ./run_sim.sh uram v_200.txt hstall        # full size, output ready in about 19% of the cycles
```

`NPMAX` is the number of pairs checked (default 128, at most 65,536); a larger set can be cut into chunks. The third argument `stall` (output ready 75% of cycles) or `hstall` stalls the output; `bram` instead of `uram` uses block RAM arrays. The run prints `PASS` when every score, path and tag matches. `rtl/env.sh` sets up Vivado for the project's cluster; change the paths for another machine.

**3. Run on the card.** The bitstream is in `bitstreams/` (check the md5 in `bitstreams/README.md`).

```
gcc -O2 -I SW/test -I SW/host -o sw_host_tool SW/host/sw_host_tool.c
./sw_host_tool genbin 25 256 8 512 my_set.txt in.bin               # writes in.bin and in.bin.meta
g++ -O2 -std=c++17 -I$XILINX_XRT/include -o host_multi SW/host/sw_xrt_host_multi.cpp -L$XILINX_XRT/lib -lxrt_coreutil -pthread
# course card runner; per set: input, repeats R inside one batch, file for the results of the last batch ("-" = do not save)
./fpga-submit design.xclbin host_multi --input in.bin --input in.bin.meta -- design.xclbin 40 3 0 inputs/in.bin 4 out.bin
```

The host arguments are `design.xclbin iterations runs power` followed by `input R output` for each set; several sets can go in one job (add their `--input` files). `power` 1 reads the board power with `xbutil` during the last set. A set with R > 1 must have no padding in its packed file (the host refuses it otherwise; choose the pair count so that it fits). Output is 128 bytes per pair: keep the saved output of one job below about 70 MB. `sw_xrt_host_ov5.cpp` (one set per run) and `link/run14.sh` are the scripts of the earlier results.

**4. Check the result.**

```
./sw_host_tool checkbinx 25 256 8 512 my_set.txt out.bin
```

A correct run prints `checkx: N records, <pairs> pairs x K=<repeats>, score mismatches 0, path mismatches 0, tag errors 0, tags with wrong count 0` and `PASS`. If a set fails, simulate it with 4 arrays to see which pair differs.

**Cases worth trying:** the corners 1 x 1, 200 x 1, 1 x 256, 200 x 256 and sizes next to a stripe boundary (multiples of 25); a reference shorter than the array (n below 28) and very short pairs back to back; identical sequences, homopolymers, strict repeats, a short query against a long reference; a batch size that is not a multiple of the array count; many pairs with the same score and several equally good paths (the C reference decides the tie). `sw_selftest` (`test/sw_selftest.c`) checks the C reference itself.

Results of the final tests and the profile: `RESULTS.md` (root) and `report/test_and_profile.pdf`.
