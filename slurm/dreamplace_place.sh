#!/bin/bash
# Run DREAMPlaceFPGA (CPU build) on a JSON config. Usage: DPF_JSON=<abs path to json> sbatch slurm/dreamplace_place.sh
#SBATCH -J dreamplace_place
#SBATCH --cpus-per-task=16
#SBATCH --mem=96G
#SBATCH --time=04:00:00
#SBATCH --exclude=node08
#SBATCH --output=logs/%x-%j.out
set -o pipefail
ulimit -s unlimited   # IFsupport/README: the capnp device reader can overflow the default stack
DP=$HOME/tools/DREAMPlaceFPGA; PY=$HOME/tools/dpf_env/bin/python
export OMP_NUM_THREADS=${SLURM_CPUS_PER_TASK:-16}
cd $DP
echo "[dpf] $(hostname) json=$DPF_JSON"; cat $DPF_JSON
/usr/bin/time -f "[dpf] wall %e s  maxrss %M KB  exit %x" $PY dreamplacefpga/Placer.py $DPF_JSON 2>&1
echo DPF_PLACE_DONE
