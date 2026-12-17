#!/usr/bin/env bash
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH --mem=16G
#SBATCH --time=02:00:00
cd /home/cs2401.02/uram/nw13/mover
source env.sh >/dev/null
v++ -c --mode hls --config hls_s2mm_o32.cfg --work_dir build/s2mm_o32
ls -la build/s2mm_o32/*.xo
