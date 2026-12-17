#!/usr/bin/env bash
#SBATCH -J geostub
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH -o /home/cs2401.02/uram/swstub/geo/job.log
source /home/cs2401.02/uram/sw10/link/mover_env.sh >/dev/null 2>&1
export DCP=/home/cs2401.02/uram/swstub/out/a120_f333_stub/diag/routed.dcp
export OD=/home/cs2401.02/uram/swstub/geo
cd $OD
vivado -mode batch -nojournal -log viv.log -source /home/cs2401.02/uram/sw10/geo/geo.tcl
rm -rf .Xil
