#!/usr/bin/env bash
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH --mem=16G
#SBATCH --time=02:00:00
cd /home/cs2401.02/uram/nw13/mover
source env.sh >/dev/null
v++ -c --mode hls --config hls_mm2s_256o32.cfg --work_dir build/mm2s_256o32
ls -la build/mm2s_256o32/*.xo
