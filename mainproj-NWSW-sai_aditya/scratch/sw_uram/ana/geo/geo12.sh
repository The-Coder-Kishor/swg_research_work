#!/usr/bin/env bash
#SBATCH -J geo12
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH -o /home/cs2401.02/uram/sw12/geo/job.log
source /home/cs2401.02/uram/sw10/link/mover_env.sh >/dev/null 2>&1
export DCP=/home/cs2401.02/uram/sw12/out/a136_f333_r12/diag/routed.dcp
export OD=/home/cs2401.02/uram/sw12/geo
cd $OD
vivado -mode batch -nojournal -log viv.log -source $OD/geo12.tcl
rm -rf .Xil
