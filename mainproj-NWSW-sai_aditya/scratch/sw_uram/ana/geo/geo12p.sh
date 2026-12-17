#!/usr/bin/env bash
#SBATCH -J geo12p
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH --mem=48G
#SBATCH -o /home/cs2401.02/uram/sw12/geo/job_p.log
source /home/cs2401.02/uram/sw10/link/mover_env.sh >/dev/null 2>&1
export DCP=/home/cs2401.02/uram/sw12/out/a136_f333_r12/diag/routed.dcp
export OD=/home/cs2401.02/uram/sw12/geo
cd $OD
vivado -mode batch -nojournal -log viv_p.log -source $OD/geo12p.tcl
rm -rf .Xil
