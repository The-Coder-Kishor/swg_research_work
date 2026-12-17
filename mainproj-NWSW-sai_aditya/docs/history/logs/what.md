[cs2401.02@rce ~]$ mkdir -p ~/fpga-client && cp /tmp/suresh-fpga/fpga-client.zip ~/fpga-client/ && cd ~/fpga-client && unzip -o fpga-client.zip && ls -R | head -60
Archive:  fpga-client.zip
   creating: fpga-client/
  inflating: __MACOSX/._fpga-client  
  inflating: fpga-client/setup.sh    
  inflating: __MACOSX/fpga-client/._setup.sh  
  inflating: fpga-client/fpga-submit  
  inflating: __MACOSX/fpga-client/._fpga-submit  
   creating: fpga-client/tests/
  inflating: __MACOSX/fpga-client/._tests  
  inflating: fpga-client/README.md   
  inflating: __MACOSX/fpga-client/._README.md  
  inflating: fpga-client/AGENTS.md   
  inflating: __MACOSX/fpga-client/._AGENTS.md  
   creating: fpga-client/test_projects/
  inflating: __MACOSX/fpga-client/._test_projects  
  inflating: fpga-client/host.cpp    
  inflating: __MACOSX/fpga-client/._host.cpp  
  inflating: fpga-client/tests/run.sh  
  inflating: __MACOSX/fpga-client/tests/._run.sh  
  inflating: fpga-client/tests/t_submit.sh  
  inflating: __MACOSX/fpga-client/tests/._t_submit.sh  
   creating: fpga-client/test_projects/gemm/
  inflating: __MACOSX/fpga-client/test_projects/._gemm  
   creating: fpga-client/test_projects/nw/
  inflating: __MACOSX/fpga-client/test_projects/._nw  
  inflating: fpga-client/test_projects/README.txt  
  inflating: __MACOSX/fpga-client/test_projects/._README.txt  
   creating: fpga-client/test_projects/vadd/
  inflating: __MACOSX/fpga-client/test_projects/._vadd  
   creating: fpga-client/test_projects/probe/
  inflating: __MACOSX/fpga-client/test_projects/._probe  
  inflating: fpga-client/test_projects/gemm/host  
  inflating: __MACOSX/fpga-client/test_projects/gemm/._host  
  inflating: fpga-client/test_projects/gemm/check.py  
  inflating: __MACOSX/fpga-client/test_projects/gemm/._check.py  
  inflating: fpga-client/test_projects/gemm/submit.sh  
  inflating: __MACOSX/fpga-client/test_projects/gemm/._submit.sh  
  inflating: fpga-client/test_projects/gemm/gen_inputs.py  
  inflating: __MACOSX/fpga-client/test_projects/gemm/._gen_inputs.py  
  inflating: fpga-client/test_projects/gemm/design.xclbin  
  inflating: __MACOSX/fpga-client/test_projects/gemm/._design.xclbin  
   creating: fpga-client/test_projects/gemm/inputs/
  inflating: __MACOSX/fpga-client/test_projects/gemm/._inputs  
  inflating: fpga-client/test_projects/nw/host  
  inflating: __MACOSX/fpga-client/test_projects/nw/._host  
  inflating: fpga-client/test_projects/nw/check.py  
  inflating: __MACOSX/fpga-client/test_projects/nw/._check.py  
  inflating: fpga-client/test_projects/nw/submit.sh  
  inflating: __MACOSX/fpga-client/test_projects/nw/._submit.sh  
  inflating: fpga-client/test_projects/nw/gen_inputs.py  
  inflating: __MACOSX/fpga-client/test_projects/nw/._gen_inputs.py  
  inflating: fpga-client/test_projects/nw/design.xclbin  
  inflating: __MACOSX/fpga-client/test_projects/nw/._design.xclbin  
   creating: fpga-client/test_projects/nw/inputs/
  inflating: __MACOSX/fpga-client/test_projects/nw/._inputs  
  inflating: fpga-client/test_projects/vadd/host  
  inflating: __MACOSX/fpga-client/test_projects/vadd/._host  
  inflating: fpga-client/test_projects/vadd/check.py  
  inflating: __MACOSX/fpga-client/test_projects/vadd/._check.py  
  inflating: fpga-client/test_projects/vadd/submit.sh  
  inflating: __MACOSX/fpga-client/test_projects/vadd/._submit.sh  
  inflating: fpga-client/test_projects/vadd/gen_inputs.py  
  inflating: __MACOSX/fpga-client/test_projects/vadd/._gen_inputs.py  
  inflating: fpga-client/test_projects/vadd/design.xclbin  
  inflating: __MACOSX/fpga-client/test_projects/vadd/._design.xclbin  
   creating: fpga-client/test_projects/vadd/inputs/
  inflating: __MACOSX/fpga-client/test_projects/vadd/._inputs  
  inflating: fpga-client/test_projects/probe/probe.cpp  
  inflating: __MACOSX/fpga-client/test_projects/probe/._probe.cpp  
  inflating: fpga-client/test_projects/probe/submit.sh  
  inflating: __MACOSX/fpga-client/test_projects/probe/._submit.sh  
  inflating: fpga-client/test_projects/probe/probe  
  inflating: __MACOSX/fpga-client/test_projects/probe/._probe  
  inflating: fpga-client/test_projects/gemm/inputs/B.bin  
  inflating: __MACOSX/fpga-client/test_projects/gemm/inputs/._B.bin  
  inflating: fpga-client/test_projects/gemm/inputs/A.bin  
  inflating: __MACOSX/fpga-client/test_projects/gemm/inputs/._A.bin  
  inflating: fpga-client/test_projects/nw/inputs/pairs.txt  
  inflating: __MACOSX/fpga-client/test_projects/nw/inputs/._pairs.txt  
  inflating: fpga-client/test_projects/vadd/inputs/b.bin  
  inflating: __MACOSX/fpga-client/test_projects/vadd/inputs/._b.bin  
  inflating: fpga-client/test_projects/vadd/inputs/a.bin  
  inflating: __MACOSX/fpga-client/test_projects/vadd/inputs/._a.bin  
.:
fpga-client
fpga-client.zip
__MACOSX

./fpga-client:
AGENTS.md
fpga-submit
host.cpp
README.md
setup.sh
test_projects
tests

./fpga-client/test_projects:
gemm
nw
probe
README.txt
vadd

./fpga-client/test_projects/gemm:
check.py
design.xclbin
gen_inputs.py
host
inputs
submit.sh

./fpga-client/test_projects/gemm/inputs:
A.bin
B.bin

./fpga-client/test_projects/nw:
check.py
design.xclbin
gen_inputs.py
host
inputs
submit.sh

./fpga-client/test_projects/nw/inputs:
pairs.txt

./fpga-client/test_projects/probe:
probe
probe.cpp
submit.sh

./fpga-client/test_projects/vadd:
check.py
design.xclbin
gen_inputs.py
host
inputs
submit.sh

./fpga-client/test_projects/vadd/inputs:
a.bin
b.bin
[cs2401.02@rce fpga-client]$ find . -maxdepth 3 -iname "README*" -o -maxdepth 3 -iname "*.md" | head
find: warning: you have specified the -maxdepth option after a non-option argument -iname, but options are not positional (-maxdepth affects tests specified before it as well as those specified after it).  Please specify options before other arguments.

./__MACOSX/fpga-client/._README.md
./__MACOSX/fpga-client/._AGENTS.md
./fpga-client/AGENTS.md
./fpga-client/README.md
./fpga-client/test_projects/README.txt
[cs2401.02@rce fpga-client]$ 

[cs2401.02@rce fpga-client]$ cat $(find ~/fpga-client -maxdepth 3 -iname "README*" | head -1)
# Running your FPGA job

Submit a job to the course's **U50** card without logging in to the FPGA machine: you
drop your files in a shared folder and your results come back there. You're identified
by your own account — no password or token.

> **Using a coding agent?** Point it at [`AGENTS.md`](AGENTS.md) for the full host-authoring
> contract (how to structure the host, produce outputs and metrics, build, and debug).

---

## Quick start

```bash
# 1. one-time setup (checks your tools, finds the drop-box)
./setup.sh

# 2. build your host — on a COMPUTE node (your prompt shows nodeNN, e.g. node05;
#    get one with:  sinteractive -c 8 -A cs2401 )
source /opt/xilinx/xrt/setup.sh
g++ -std=c++17 -O2 -o host host.cpp -I"$XILINX_XRT/include" -L"$XILINX_XRT/lib" \
    -lxrt_coreutil -lpthread -Wl,--allow-shlib-undefined

# 3. check it, then submit
./fpga-submit --check design.xclbin host        # catches mistakes in seconds, no card used
./fpga-submit design.xclbin host -- design.xclbin
```

Your result lands in a new `fpga-results-<time>-<id>/` folder. Open `meta/status`
(should say `completed`) and your output in `out/`.

## Three things that trip everyone up

1. **Build on a *compute* node, not the login node**, and `source /opt/xilinx/xrt/setup.sh`
   first — otherwise `g++` can't find `xrt/xrt_bo.h`.
2. **Keep `-std=c++17`** in the build command — XRT's headers need it.
3. **Your host must take the xclbin path** — it isn't passed for you. Either read
   `./design.xclbin` from the current folder, or accept it as an argument and submit with
   `-- design.xclbin` (as above). A host that assumes a fixed path just fails with its own
   error.

---

## Step by step

### 1. Setup (once)
```bash
./setup.sh
```
Checks you have `bash`, `python3`, `tar`, makes the scripts runnable, and confirms the
drop-box is reachable. No root, no downloads. If it says the drop-box isn't found, your
instructor will give you the path to set:
```bash
export FPGA_GATE_SPOOL=/home/sricharan.v/fpga-gate/spool
```

### 2. Build your host
**Start from the included [`host.cpp`](host.cpp)** — a working skeleton that already follows every
rule here (reads `./design.xclbin`, opens device 0, writes outputs + metrics to the result
folder); adapt the kernel name, buffers, and arguments to your design.

Get a compute node (`sinteractive -c 8 -A cs2401`; your prompt will show `nodeNN`), then:
```bash
source /opt/xilinx/xrt/setup.sh
g++ -std=c++17 -O2 -o host host.cpp -I"$XILINX_XRT/include" -L"$XILINX_XRT/lib" \
    -lxrt_coreutil -lpthread -Wl,--allow-shlib-undefined
```
Write your host so that:
- it **gets the xclbin path** from `./design.xclbin` or from its arguments (see #3 above);
- it opens the card as **device 0** (`xrt::device(0)`) — inside the sandbox that's the U50;
- it reads any inputs as **`inputs/<name>`** and writes outputs to the **current folder**
  (everything you create there comes back to you; `/tmp` is scratch).

Your `design.xclbin` must be a **hardware** build for the U50 (`make hw`, not `hw_emu`).

### 3. Check, then submit
```bash
./fpga-submit --check design.xclbin host        # dry run: same checks the gate does, no card slot used
./fpga-submit design.xclbin host -- <host-params if any>
```
`fpga-submit` prints a job id, shows the queue while it waits, then unpacks your result.
Come back to a job later with:
```bash
./fpga-submit --status <id>     # where it is in the queue / card state
./fpga-submit --wait   <id>     # wait for it and unpack the result
```

### 4. Read your result
In `fpga-results-<time>-<id>/`:

| File | What |
|---|---|
| `meta/status` | `completed`, `rejected`, `timeout`, `killed:…`, or `error` |
| `meta/exit_code` | your host's exit code (`0` = success) |
| `meta/stdout.txt`, `meta/stderr.txt` | your host's own output — **look here first if it failed** |
| `meta/reason` | why the gate rejected or stopped it, when that's the cause |
| `meta/gate-log.txt` | the steps the service ran |
| `out/…` | the files your host wrote |

---

## Including extra files

Add these to the `fpga-submit` (or `--check`) command:

| Flag | For |
|---|---|
| `--input FILE` | an input file your host reads (repeatable) → arrives in `inputs/` |
| `--lib FILE` | a shared library (`.so`) your host needs that isn't on node08 (repeatable) |
| `--xrt-ini FILE` | an `xrt.ini` to tune XRT |
| `--env K=V` | a tuning variable (repeatable): `OMP_NUM_THREADS`, `MALLOC_ARENA_MAX`, etc. |
| `-- ARG...` | everything after `--` is passed to your host as arguments |

Example:
```bash
./fpga-submit design.xclbin host --input data.bin --lib libfoo.so -- design.xclbin --iters 10
```

## Limits

- **One job on the card at a time**, and your whole run has a **5-minute cap**. Do CPU-only
  work (reference checks, data prep) *before* submitting, not inside the job.
- **2 jobs waiting** at once, a few per hour. A 3rd submission replaces your oldest waiting one.
- Up to **8 GiB** memory; **64 MiB** of results come back (`out/` plus `meta/`); stdout/stderr
  capped at 8 MiB each.
- Over any limit → the job is stopped and the reason is in `meta/`.
- Probing or attacking the service is logged (with file hashes) and treated as misconduct.

## Troubleshooting

| You see | Fix |
|---|---|
| `xrt/xrt_bo.h: No such file` (building) | `source /opt/xilinx/xrt/setup.sh` on a **compute** node first |
| build error in `boost/any.hpp` | add `-std=c++17` to `g++` |
| `status: failed`, `exit_code` ≠ 0, stderr shows your own usage/error | your program's bug — e.g. it needs the xclbin path (`-- design.xclbin` or read `./design.xclbin`) |
| `rejected` + "not an xclbin" / "hw_emu" | you submitted an emulation image — build with `make hw` |
| `rejected` + "host needs glibc …" | built on too new a system — build on an RCE compute node |
| `rejected` + "needs libraries …" | ship the named `.so` files with `--lib` |
| `rejected` + "uses host memory" | rebuild without host-memory banks |
| `rejected` + "needs a card reset by staff" | a previous run of this design left the card busy — resubmit after another job runs, or ask staff |
| `two files named 'X'` | two inputs/libs share a filename — rename one |
| `drop-box … not found` | the shared mount isn't up, or set `FPGA_GATE_SPOOL` (ask your instructor) |
| nothing comes back | `./fpga-submit --status <id>` — the service may be busy or down |

## Testing this kit (optional)
```bash
tests/run.sh
```
Builds a bundle, has a fake gate return a result, and checks it unpacks safely — no card
or network needed.
[cs2401.02@rce fpga-client]$ 