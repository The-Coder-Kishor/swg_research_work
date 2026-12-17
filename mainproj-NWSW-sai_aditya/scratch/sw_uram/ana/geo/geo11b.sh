#!/usr/bin/env bash
#SBATCH -J geo11
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH -o /home/cs2401.02/uram/sw11/geo/job_b.log
source /home/cs2401.02/uram/sw10/link/mover_env.sh >/dev/null 2>&1
export DCP=/home/cs2401.02/uram/sw11/out/a120_f333_r11/diag/routed.dcp
export OD=/home/cs2401.02/uram/sw11/geo
cd $OD
vivado -mode batch -nojournal -log viv_b.log -source $OD/geo11b.tcl
rm -rf .Xil
