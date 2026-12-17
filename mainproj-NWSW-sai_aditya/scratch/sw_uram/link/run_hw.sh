#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
NA="${1:?usage: ./run_hw.sh <NA> [FREQ_MHZ]}"
FREQ="${2:-300}"
mkdir -p logs
N="swhw_a${NA}_f${FREQ}"
sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 --cpus-per-task=8 --mem=64G --time=09:00:00 --exclude=node05 --output="logs/$N-%j.log" --wrap="bash $PWD/sw_job.sh $NA $FREQ"
echo "log: logs/$N-<jobid>.log"
echo "output: ../out/a${NA}_f${FREQ}/"
