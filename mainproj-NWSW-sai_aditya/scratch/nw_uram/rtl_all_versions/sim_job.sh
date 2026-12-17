#!/usr/bin/env bash
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 2
#SBATCH --mem=32G
#SBATCH --time=04:00:00
# usage: sbatch sim_job.sh <NA> <NBRAM> <NPMAX> <vec>
cd /home/cs2401.02/uram/nw_uram/rtl
NA=$1 NBRAM=$2 NPMAX=$3 ./run_sim.sh uram $4 2>&1 | tail -8
