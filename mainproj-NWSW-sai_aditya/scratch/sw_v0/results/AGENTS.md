# AGENTS.md — building an FPGA host for the course gate

Guidance for a coding agent working on a student's U50 project. The job is submitted to
a shared card through a gatekeeper service; this file is the contract your code must meet
and how to produce results, outputs, and metrics that come back correctly. `host.cpp` in
this folder is a working skeleton that already follows all of it — start from it.

## How submission works (the mental model)

The student never logs in to the FPGA machine. `fpga-submit` bundles their files, drops
them on a shared folder, and a worker runs the job **inside a locked-down sandbox on the
U50**, then returns a result folder. You are writing the **host program** that drives the
kernel inside that sandbox.

```
./fpga-submit design.xclbin host [--input F]... [--lib L]... [-- ARG...]
   → runs: ./host ARG...   in a sandbox, cwd = the result dir, with the card as device 0
   → returns: fpga-results-<time>-<id>/  containing meta/ and out/
```

## The contract your host MUST satisfy

1. **Get the xclbin path from `argv`, or default to `./design.xclbin`.** The gate does NOT
   pass it automatically and there is no fixed absolute path. `./design.xclbin` is present
   in the working directory. A host that hard-codes a path, or requires an argument it isn't
   given, fails immediately with its own usage error and a non-zero exit code.
2. **Open the card as device 0** (`xrt::device(0)`). Inside the sandbox only the U50 is
   visible, so index 0 is the U50. By-BDF `0000:02:00.1` also works.
3. **Read inputs from `./inputs/<name>`** (the `--input` files land there) and **write every
   output to the current directory** (or subfolders of it). The current directory *is* the
   result folder: everything you create there is returned in the result's `out/`. `/tmp` is
   writable scratch that is NOT returned.
4. **Return 0 on success, non-zero on failure.** The exit code is reported as
   `meta/exit_code`; your stdout/stderr are captured as `meta/stdout.txt` / `meta/stderr.txt`.
5. **The design must be a hardware build** for the U50 (`v++ -t hw`, VBNV `xilinx_u50_…`) and
   must not use host memory. Emulation images and host-memory designs are rejected before the
   card, so don't target them.

## Producing results, outputs, and metrics

- **Results / outputs:** write files to the working directory. Example: a binary result
  `result.bin`, a text summary, CSVs — all come back under `out/`. Keep the total under the
  result cap (64 MiB); larger files are dropped and noted in `meta/outputs_dropped`.
- **Metrics:** measure on the host and emit them two ways so they're easy to consume:
  - a machine-readable file, e.g. `metrics.txt` with `key value` lines
    (`kernel_ms`, `throughput_gbps`, `pass`), written to the working directory; and
  - a one-line summary on stdout (`RESULT: PASS kernel=7.6 ms …`), which ends up in
    `meta/stdout.txt`.
  Time the kernel with `std::chrono` around `run.wait()` only (buffers already synced), so
  the number reflects kernel time, not transfer or setup. Run a few iterations and report the
  median if you need a stable figure — but keep the whole run within the time cap.
- **Correctness:** compute a golden reference on the CPU, compare, and fold the verdict into
  both the exit code and the metrics (`pass 0/1`).

## Building (exact, and the usual failures)

Build on an **RCE compute node** (prompt shows `nodeNN`; get one with
`sinteractive -c 8 -A cs2401`), never the login node.

```bash
source /opt/xilinx/xrt/setup.sh          # sets $XILINX_XRT — required, or headers aren't found
g++ -std=c++17 -O2 -o host host.cpp -I"$XILINX_XRT/include" -L"$XILINX_XRT/lib" \
    -lxrt_coreutil -lpthread -Wl,--allow-shlib-undefined
```
- `xrt/xrt_bo.h: No such file` → `$XILINX_XRT` not set (didn't source `setup.sh`, or on the login node).
- error in `boost/any.hpp` → `-std=c++17` is missing; it's required by XRT's headers.
- If the host needs a shared library that isn't on node08, submit it with `--lib libfoo.so`;
  the gate pre-checks that every needed `.so` is present and rejects in seconds otherwise.
- The build must target node08's toolchain: glibc ≤ 2.31, libstdc++ GLIBCXX ≤ 3.4.28 — an
  RCE compute node satisfies this; a newer machine does not.

## Validate before submitting

Always dry-run the gate's own checks locally — it uses no card slot and catches mistakes in
seconds:
```bash
./fpga-submit --check design.xclbin host
```
Fix any `FAIL` line before submitting. Then:
```bash
./fpga-submit design.xclbin host              # host reads ./design.xclbin by default
./fpga-submit design.xclbin host -- design.xclbin   # or pass it explicitly
```

## Limits to design within

- **One job on the card at a time; a 5-minute wall-clock cap** on the whole host run (plus a
  CPU cap). Do CPU-only work (reference generation, data prep) outside the job.
- **8 GiB memory.** This is an address-space cap, so avoid gratuitous large mappings and
  many threads' arenas; `MALLOC_ARENA_MAX` is set low for you. You may pass tuning vars with
  `--env` (`OMP_NUM_THREADS`, etc.).
- **64 MiB of results**, stdout/stderr 8 MiB each. Up to 2 jobs queued per account, a few per
  hour (ask staff for a higher per-user rate if iterating).
- No network, no access to other users' files. A job past a limit is stopped with the reason
  in `meta/`.

## Debugging a failed run

Read the result folder, in this order:
1. `meta/status` — `completed` / `failed` / `rejected` / `timeout` / `killed:…` / `error`.
2. `meta/exit_code` and `meta/stderr.txt` — for `failed`, this is your host's own error
   (usage, exception, wrong kernel name, bad argument list).
3. `meta/reason` — for `rejected`/`timeout`, why the gate stopped it.
4. `meta/gate-log.txt` — the stages the gate ran.

`rejected` almost always means a build/packaging issue (emulation image, wrong target, too-new
glibc, missing lib, host memory); `failed` almost always means a bug in the host or kernel.

## Do / don't

- DO get the xclbin from argv or `./design.xclbin`; open device 0; write outputs to cwd;
  return a meaningful exit code; emit metrics to a file and stdout.
- DON'T hard-code paths, assume a network or other users' files, write only to `/tmp`
  (not returned), target emulation or host-memory, or build on the login node / a newer OS.
