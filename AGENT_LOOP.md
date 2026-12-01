# Agent loop: reach 2 TCUPS SWG on the U50

You are working in this repo on the SLURM build server. Read `README.md`, `config.sh`, `slurm/*.sh` and
`designs/swg_v2/NOTES.md` first. Goal: a U50 chip running local-affine SWG with traceback at L=256 that is
**bit-exact against `tools/swg_ref.py`**, at **≥ 2,000 GCUPS** (kernel alns/s × 256² / 1e9).
Target raised from 1,500 to 2,000 on 2026-12-01; the current plan is `designs/PLAN_2TCUPS.md`. The known-good
baseline is `PRESET=proven` (523 GCUPS, measured).

## Rules
- Submit jobs only through `sbatch` (`bash slurm/submit.sh <preset> <stage>`). Never run Vitis on the login node.
  Poll with `squeue -u $USER` and `tail logs/*`. Sleep 5–10 min between polls. Don't busy-wait.
- Correctness is a gate, not a goal. Throughput doesn't count until csim passes:
  - every base run is exact with no flags (`CSIM_PASS`);
  - every `*mut*` run fails.
  Never weaken `csim/list_*.txt`, the mutant check or `tools/swg_ref.py` to get a pass.
- Change one thing per iteration. For every iteration, add an entry to `designs/<d>/NOTES.md` with:
  the hypothesis, the change, the numbers (LUT/engine, OOC Fmax, II, csim result) and keep/revert.
  Commit after each kept iteration with a clear message. Don't push.
- Make a new design variant by copying the tree (`designs/swg_v3_<idea>`) and adding a preset in `config.sh`.
  Leave `swg_short3cs_a` untouched.
- Card runs (user-authorized 2026-11-30): the U50 is in node08 (shares /home with this server over NFS, so no file
  transfer). Use only `bash run/card_run.sh <build_name> [build_jobid]`: it ssh-es to node08, loads `u50`, selects the
  U50 by BDF 0000:02:00.1 (node08 also has a VCK5000, so never by index) and runs `run_perf.sh` under a lock.
  Don't run anything else on node08.

## Loop (per variant)
1. **csim**: `bash slurm/submit.sh <p> csim`. Fix compile errors and mismatches until `CSIM_PASS`.
2. **cosim**: write `slurm/cosim.sh` if it doesn't exist yet. It runs Vitis HLS `cosim_design` on a small case
   (PE=32, NB=1, ~50 pairs, `-DMAX_QUERY_LENGTH=32`). Use the csim testbench `designs/<d>/tb/tb_local_affine.cpp`
   and compare its output with swg_ref. It must pass with no deadlock and no mismatch. Rerun it whenever the
   dataflow, streams or hls::task structure changes.
3. **csynth**: `bash slurm/submit.sh <p> csynth`. Check `out/csynth/<build>/` for II=1 on the fill loop, no II
   violations, estimated Fmax ≥ 300, and the per-engine LUT/FF.
4. **OOC**: `bash slurm/submit.sh <p> ooc`. `out/ooc/*/summary.txt` gives LUT/engine, Fmax, the number of
   engines that fit, and the projected GCUPS. This is the number to optimize.
5. **Improve**: **follow the ranked levers in `designs/PLAN_2TCUPS.md`** (clock C*, memory M*, LUT A*). Background: `designs/PLAN_1TCUPS.md`. It has the target arithmetic
   (≤ ~105 fill LUT/PE, 16-18 engines) and what the 2 TCUPS NW-short design does differently. The older list follows: pick the biggest lever from the OOC report (worst path in `proc_worst_FillTask.rpt`, LUT
   hierarchy in `util_hier.rpt`). Candidates, in rough order:
   - shrink the cell (narrower differences, drop redundant state);
   - C-slow only if Fmax < ~380 OOC;
   - a score-only fill with a separate banded traceback engine;
   - adders in DSPs;
   - 2-row PEs;
   - more engines per CU to amortize the walker and I/O.

   Then go back to step 1.
6. **Build**: only once OOC projects ≥ 2,000 GCUPS, for a milestone in PLAN_2TCUPS.md, for a placement-only relink of an existing XO (or after 6 iterations stop gaining > 5 %, then build the
   best one). Set NB/NK in the preset so the engines fit with ~15 % LUT headroom. Run
   `bash slurm/submit.sh <p> build`. On failure (timing, routing, `impl ERROR`), read `builds/<b>/impl/` and the
   log, then fix it: reduce NK, change the SLR split or the place directive. Resubmit.
7. When `BUILD_DONE` appears, report:
   - the bundle path `dist/<build>.tar.gz` and the achieved clock (`builds/<b>/freq.txt`);
   - the projected GCUPS;
   - the on-device numbers: run `bash run/card_run.sh <build>` (or start it with the build job id right after
     submitting, so it waits and runs automatically) and report the tput line (GCUPS, EXACT/FAIL) from
     `results/card/<build>/card.log`.

Keep a running summary table of all variants (preset, LUT/engine, OOC Fmax, engines, projected GCUPS, status)
at the top of `designs/README_PROGRESS.md`.
