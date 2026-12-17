#!/usr/bin/env bash
# usage: ./run_var.sh <NA> <FREQ> <TAG> [extra v++ args]
set -euo pipefail
cd "$(dirname "$0")"
NA="${1:?NA}"; FREQ="${2:?FREQ}"; TAG="${3:?TAG}"; shift 3
mkdir -p logs
N="nwhw_a${NA}_f${FREQ}${TAG}"
sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 --cpus-per-task=8 --mem=64G --time=09:00:00 --exclude=node05 --output="logs/$N-%j.log" --export=ALL,TAG="$TAG",VPP_EXTRA="$*" --wrap="bash $PWD/nw_job.sh $NA $FREQ"
