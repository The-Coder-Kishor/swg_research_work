#!/usr/bin/env bash
# usage: ./run_var.sh <NA> <TAG> [extra v++ args]
set -euo pipefail
cd "$(dirname "$0")"
NA="${1:?NA}"; TAG="${2:?TAG}"; shift 2
mkdir -p logs
N="swhw_a${NA}${TAG}"
sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 --cpus-per-task=8 --mem=64G --time=09:00:00 --exclude=node05 --output="logs/$N-%j.log" --export=ALL,TAG="$TAG",VPP_EXTRA="$*" --wrap="bash $PWD/sw_job.sh $NA 300"
