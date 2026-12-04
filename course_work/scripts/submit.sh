#!/bin/bash
# Reusable sbatch wrapper: sources env, activates U50 toolchain, runs the given command.
# Usage: sbatch [sbatch opts] scripts/submit.sh <command...>
#SBATCH --partition=debug
#SBATCH --cpus-per-task=8
#SBATCH --mem=32G
#SBATCH --output=/home/aditya.shankar/genomic_ternary_packing_idea/logs/slurm-%j.out
#SBATCH --exclude=node08
set -eo pipefail
source ~/.bashrc >/dev/null 2>&1 || true
u50 >/dev/null 2>&1 || true   # node05: XRT setup.sh calls the missing lsb_release (rc 127) — harmless, but set -e aborted here
# node05 (2026-11-28): no libtinfo.so.5 -> Vivado cannot load libxv_commontasks.so; map it to the system libtinfo.so.6
if ! ldconfig -p 2>/dev/null | grep -q 'libtinfo.so.5'; then export LD_LIBRARY_PATH=$HOME/lib/compat:$LD_LIBRARY_PATH; fi
export SCRATCH_BASE=/scratch/$USER/tpack
mkdir -p "$SCRATCH_BASE"
echo "[submit] host=$(hostname) job=$SLURM_JOB_ID cpus=$SLURM_CPUS_PER_TASK start=$(date -Is)"
echo "[submit] cmd: $*"
eval "$@"
rc=$?
echo "[submit] end=$(date -Is) rc=$rc"
exit $rc
