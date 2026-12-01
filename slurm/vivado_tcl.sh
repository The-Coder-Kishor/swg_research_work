#!/bin/bash
# Run a Vivado batch Tcl script on a compute node (never on the login node).
# Usage: TCL=<script.tcl> [TCL_ARGS="..."] sbatch slurm/vivado_tcl.sh
#SBATCH -J swg_vtcl
#SBATCH --cpus-per-task=4
#SBATCH --mem=48G
#SBATCH --time=02:00:00
#SBATCH --exclude=node01,node04,node05,node08
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"
source /home/Xilinx/2025.1/Vivado/settings64.sh >/dev/null 2>&1
W=${SCRATCH:-/scratch/$USER/swg}/vtcl_$SLURM_JOB_ID; mkdir -p $W; cd $W
echo "[vtcl] $(hostname) TCL=$TCL"
vivado -mode batch -nojournal -nolog -source $TCL ${TCL_ARGS:+-tclargs $TCL_ARGS} 2>&1 | tail -n 200
cd /; rm -rf $W; echo VTCL_DONE
