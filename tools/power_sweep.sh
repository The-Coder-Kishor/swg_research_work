#!/bin/bash
# Sustained-load power vs kernel clock on the U50 (login node -> node08). For each MHz: a copy of <build>'s xclbin with
# the kernel clock lowered (tools/xclbin_setclk.sh, timing-safe), then the build's host with --idle-wait 3 (xclbin
# loaded, idle) + --duration D (kernel-only passes back to back), sampled by run/card_guard.sh. Stops at the first
# failure or guard trip. Output: out/power_sweep/<build>/<MHz>.{csv,json,err} and a summary line per clock.
#   bash tools/power_sweep.sh <build> "<MHz list>" [D=5]     env HBM=<MHz>: also lower hbm_aclk (out dir suffix _hbm<MHz>)
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); cd $REPO
B=${1:?build}; FL=${2:?MHz list}; D=${3:-5}; BDF=0000:02:00.1
RUN=$REPO/results/card/$B/run; HOST=$RUN/host_nb4_L256; DATA=$RUN/data__n200000_s3_p2_m3_m2_m1/pairs.txt
O=$REPO/out/power_sweep/$B${HBM:+_hbm$HBM}; mkdir -p $O
[ -x $HOST ] && [ -s $DATA ] || { echo "need a finished card run of $B (host + data)"; exit 2; }
for F in $FL; do
  BN=${B}_clk$F${HBM:+_hbm$HBM}
  [ -s dist/$BN.tar.gz ] || bash tools/xclbin_setclk.sh $B $F $HBM >/dev/null
  mkdir -p $O/x; tar -C $O/x -xzf dist/$BN.tar.gz $BN/$BN.xclbin; X=$O/x/$BN/$BN.xclbin
  ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; exec 9>/tmp/swg_card_\$(id -u).lock; flock 9; \
    PMAX=${PMAX:-66} I12MAX=${I12MAX:-5.2} TMAX=${TMAX:-85} bash $REPO/run/card_guard.sh $BDF $O/$F.csv & G=\$!; \
    HOST_CU_TIMES=0 $HOST --xclbin $X --bdf $BDF --pairs $DATA --out $O/$F.kernel.txt --nk 4 --match 2 --mismatch -3 --open -2 --extend -1 \
      --kb 3125 --reps 1 --inflight 8 --mode evloop --pin 2 --idle-wait 3 --duration $D > $O/$F.json 2> $O/$F.err; echo rc=\$? > $O/$F.rc; \
    sleep 2; kill \$G; xbutil program -d $BDF -u $REPO/builds/vadd/vadd.xclbin >/dev/null 2>&1'" > /dev/null 2>&1
  python3 - $O $F <<'P'
import json, sys
o, f = sys.argv[1], sys.argv[2]
rows = [l.split() for l in open(f"{o}/{f}.csv") if l[0].isdigit()]
rows = [(float(r[0]), float(r[1]), float(r[2]), float(r[3]), float(r[4])) for r in rows if len(r) == 5]
rc = open(f"{o}/{f}.rc").read().strip()
try: h = json.load(open(f"{o}/{f}.json"))
except Exception: h = {}
def win(a, b): return [r for r in rows if a <= r[0] <= b]
idle = win(h.get("idle_start_epoch", 0) + 0.5, h.get("idle_end_epoch", 0)); load = win(h.get("sustain_start_epoch", 0) + 0.5, h.get("sustain_end_epoch", 0))
m = lambda v, i: (sum(x[i] for x in v) / len(v), max(x[i] for x in v)) if v else (0, 0)
pi, pl, il, tl, vl = m(idle, 1), m(load, 1), m(load, 2), m(load, 3), m(load, 4)
print(f"{f} MHz {rc}: idle {pi[0]:.1f} W | load mean {pl[0]:.1f} W peak {pl[1]:.1f} W, 12V peak {il[1]:.2f} A, "
      f"VCCINT peak {vl[1]:.1f} A, FPGA peak {tl[1]:.0f} C, passes {h.get('sustain_passes', '?')}, n={len(load)}")
P
  grep -q GUARD_TRIP $O/$F.csv && { echo "STOP: guard trip at $F MHz"; exit 3; }
  grep -q "rc=0" $O/$F.rc || { echo "STOP: host failed at $F MHz"; cat $O/$F.err | tail -3; exit 4; }
done
