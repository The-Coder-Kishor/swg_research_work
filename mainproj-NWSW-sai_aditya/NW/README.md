# NW (Needleman-Wunsch-Gotoh, affine, full traceback): final design

Build nw14a of 2026-11-28: 134 arrays of 50 PEs (128 URAM + 6 BRAM traceback memory), 256-bit input, kernel clock 350 MHz, worst slack +0.014 ns.
Card result: 2,309 GCUPS kernel only, 2,211 GCUPS overlapped end to end (260,000 pairs per run, best of 3 runs); the R=1 output passes `checkbinx` (260,000 records, 0 mismatches). Details: `results/nw/card_2026-11-28_nw14.txt`; story: `report/changes_nw.pdf`.

- `rtl/`: the sources of nw14a (`nw_pe.v`, `nw_chain.v`, `nw_array.v` are NW; `sw_unit.v`, `sw_top.v`, `sw_axis.v`, `sw_kernel.v`, `nw_wcap.v` are the shared framework with the pipelined result collector).
- `sim/`: `tb_sw_top.v`, `run_sim.sh` (environment: `P=50 WB=256 MAXS=4 NA=<arrays> NBRAM=<bram arrays>`), `run_all.sh`, `sim_big.sh`; vectors come from `test/` (generated).
- `host/`: `nw_host.h` (256-bit packing), `nw_host_tool.c` (genbin / checkbinx), `nw_xrt_host_ov5.cpp` (the host of the earlier card results), `nw_xrt_host_multi.cpp` (several sets per job, used for the final verification), `pcie_bidir.cpp` (host-only PCIe test).
- `link/`: `job_nw.sh`, `nw_job.sh`, `kclk.tcl`, `pblk.tcl`, `post_route.tcl`, `link.cfg`, `runnw14.sh` (the card run).
- `mover/`: the 64-beat-burst movers used by the build (`movers_256o32.cpp` input, `movers_s2mm_o32.cpp` output) and the earlier ones.
- `test/`: `gen_nw_vec.c` (vector generator, golden = the C reference in `nw_core.h`), `make_vectors.sh` (regenerates `v_small`, `v_mix`, `v_200` and the edge set exactly), `nw_selftest.c` (checks the C reference against exhaustive enumeration and an independent DP), `v_small.txt` (60 pairs, the only stored set).
- `synth/`: `synth_array.tcl`, `synth_unit.tcl`, `arr_run.sh` (out-of-context area and timing runs; results in `results/nw/arr_*`).

The notes written before the build are in `docs/history/NW_README_before_build_2026-11-27.md`.

## How to use and test it

What the design accepts: global alignment (affine gap, full traceback); query length m from 1 to 200 and reference length n from 1 to 256; bases A, C, G, T (2 bits); match +2, mismatch -1, gap open 3 (first base of a gap), gap extend 1; one result per pair: tag, score, path (M / E / F operations) and end cell. The tag has 16 bits, so one batch holds at most 65,536 different pairs (it may repeat the same set, as the card runs did). A pair outside the length limits is skipped by the packer (`genbin: X of Y pairs fit`). Results may return in any order; the checker matches them by tag.

**1. Make a test set.** The generator writes a vector file with the answer from the C reference (`test/nw_core.h`); the same command always writes the same file.

```
cd NW/test && ./make_vectors.sh                 # v_small, v_mix, v_200, v_edge (38,672 pairs, 24 MB)
gcc -O2 -o gen_nw gen_nw_vec.c
./gen_nw my_set.txt <pairs> <m low> <m high> <mode> <n max> <fixed n>
```

Modes: 0 mixed kinds, 1 mutated copies, 3 unrelated sequences, 4 a mutated core inside random flanks, 5 the edge grid (ignores the other arguments). Examples: `./gen_nw t.txt 65000 150 150 3 256 150` (65,000 unrelated pairs of exactly 150 x 150), `./gen_nw t.txt 65000 100 200 1 256 0` (mutated pairs, query 100 to 200). A hand-written case needs its golden answer: call `nw_align()` as the generator does. File format: a first line with the number of pairs, then per pair the lines `m n`, query codes (A 0, C 1, G 2, T 3), reference codes, score, number of operations, the operations (0 match or mismatch, 1 gap in one sequence, 2 gap in the other), and the end cell `i j`.

**2. Simulate (Vivado xsim).**

```
cd NW/sim && NA=4 P=50 WB=256 MAXS=4 NPMAX=400 ./run_sim.sh uram v_mix.txt            # 4 arrays, check the first 400 pairs of the set
NA=134 NBRAM=6 P=50 WB=256 MAXS=4 NPMAX=128 ./run_sim.sh uram v_200.txt hstall        # full size, output ready in about 19% of the cycles
```

`NPMAX` is the number of pairs checked (default 128, at most 65,536); a larger set can be cut into chunks. The third argument `stall` (output ready 75% of cycles) or `hstall` stalls the output; `bram` instead of `uram` uses block RAM arrays. The run prints `PASS` when every score, path and tag matches. `rtl/env.sh` sets up Vivado for the project's cluster; change the paths for another machine.

**3. Run on the card.** The bitstream is in `bitstreams/` (check the md5 in `bitstreams/README.md`).

```
gcc -O2 -I NW/test -I NW/host -o nw_host_tool NW/host/nw_host_tool.c
./nw_host_tool genbin 50 256 4 512 256 my_set.txt in.bin               # writes in.bin and in.bin.meta
g++ -O2 -std=c++17 -I$XILINX_XRT/include -o host_multi NW/host/nw_xrt_host_multi.cpp -L$XILINX_XRT/lib -lxrt_coreutil -pthread
# course card runner; per set: input, repeats R inside one batch, file for the results of the last batch ("-" = do not save)
./fpga-submit design.xclbin host_multi --input in.bin --input in.bin.meta -- design.xclbin 40 3 0 inputs/in.bin 4 out.bin
```

The host arguments are `design.xclbin iterations runs power` followed by `input R output` for each set; several sets can go in one job (add their `--input` files). `power` 1 reads the board power with `xbutil` during the last set. A set with R > 1 must have no padding in its packed file (the host refuses it otherwise; choose the pair count so that it fits). Output is 128 bytes per pair: keep the saved output of one job below about 70 MB. `nw_xrt_host_ov5.cpp` (one set per run) and `link/runnw14.sh` are the scripts of the earlier results.

**4. Check the result.**

```
./nw_host_tool checkbinx 50 256 4 512 256 my_set.txt out.bin
```

A correct run prints `checkx: N records, <pairs> pairs x K=<repeats>, score mismatches 0, path mismatches 0, tag errors 0, tags with wrong count 0` and `PASS`. If a set fails, simulate it with 4 arrays to see which pair differs.

**Cases worth trying:** the corners 1 x 1, 200 x 1, 1 x 256, 200 x 256 and sizes next to a stripe boundary (multiples of 50); a reference shorter than the array (n below 53) and very short pairs back to back; identical sequences, homopolymers, strict repeats, a short query against a long reference; a batch size that is not a multiple of the array count; many pairs with the same score and several equally good paths (the C reference decides the tie). `nw_selftest` (`test/nw_selftest.c`) checks the C reference itself.

Results of the final tests and the profile: `RESULTS.md` (root) and `report/test_and_profile.pdf`.
