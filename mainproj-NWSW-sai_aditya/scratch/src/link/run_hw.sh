#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
NA="${1:?usage: ./run_hw.sh <NA> [FREQ_MHZ] [SFX, e.g. _lean]}"
FREQ="${2:-300}"
SFX="${3:-}"
mkdir -p logs
N="nwhw_a${NA}_f${FREQ}${SFX}"
XO="../rtl/pack_p25_a${NA}_n256_s8/nw_kernel.xo"
XM="../mover/build/mm2s${SFX}/nw_mm2s.xo"
XS="../mover/build/s2mm${SFX}/nw_s2mm.xo"
CMD="source ../mover/env.sh >/dev/null; set -e; for i in $(seq -s ' ' 90); do [ -f $XO ] && [ -f $XM ] && [ -f $XS ] && break; sleep 20; done; test -f $XO; test -f $XM; test -f $XS; make hw NA=$NA FREQ=$FREQ SFX=$SFX"

sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 \
       --cpus-per-task=8 --mem=64G --time=09:00:00 --exclude=node05 \
       --output="logs/$N-%j.log" --wrap="$CMD"
echo "log: logs/$N-<jobid>.log"
echo "output: build/hw_a${NA}_f${FREQ}${SFX}/nw.xclbin"
