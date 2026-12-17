#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
P="${1:?usage: ./run_hls.sh <P> [csim=0|1]}"
C="${2:-0}"
N="nwd2chain_p${P}"

mkdir -p logs
cat > "$N.cfg" <<EOF
part=xcu50-fsvh2104-2-e

[hls]
flow_target=vivado
syn.file=nw_dchain2.cpp
syn.cflags=-DNW_P=$P
syn.top=nw_dchain2
tb.file=tb_nw_dchain2.cpp
tb.file=nw_ref_wrap.c
tb.cflags=-DNW_P=$P
clock=3.5ns
clock_uncertainty=15%
EOF

CMD="source ./env.sh >/dev/null; "
if [ "$C" = "1" ]; then
  CMD+="vitis-run --mode hls --csim --config $N.cfg --work_dir $N; "
fi
CMD+="v++ -c --mode hls --config $N.cfg --work_dir $N"

sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 \
       --cpus-per-task=8 --mem=16G --time=01:00:00 --exclude=node05 \
       --output="logs/$N-%j.log" --wrap="$CMD"
echo "log: logs/$N-<jobid>.log"
echo "report: $N/hls/syn/report/nw_dchain2_csynth.rpt"
