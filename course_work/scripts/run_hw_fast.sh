#!/bin/bash
# run_hw_fast.sh: run_hw.sh for dphls_fast builds. If build_params.txt has -DFAST_IO, uses host/bin/host_gl_fast_*
# (host/host_gl_fast.cpp -DFAST_IO, block-major inputs; built by scripts/build_host_fast.sh); otherwise the stock host_gl.
# Run one hardware experiment on node08 (U50 @ 0000:02:00.1). Call from any node; it sshes to node08.
# Usage: scripts/run_hw.sh <build_name> <kind: mix|full|pbsim|edge> <npairs> <seed> [run_tag] [extra host args...]
#   build_name = dir under builds/ (gl_<scheme>_pe<PE>_nb<NB>_nk<NK>_L<LEN>[_tag])
# Produces results/<build_name>__<kind>_n<npairs>_s<seed>[_tag].json (+ .kernel.txt only on mismatch)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; KIND=$2; N=$3; SEED=$4; RTAG=${5:-}; shift 5 || shift $#; HARGS="$*"
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/'); NK=$(echo $B | sed -E 's/.*_nk([0-9]+)_.*/\1/'); L=$(echo $B | sed -E 's/.*_L([0-9]+).*/\1/')
XCL=$(ls $REPO/builds/$B/*.xclbin | grep -v link | head -1)
PE=$(echo $B | sed -E 's/.*_pe([0-9]+)_.*/\1/'); SCH=$(echo $B | sed -E 's/^gl_([a-z0-9]+)_pe.*/\1/')
# LONG_TILE builds (integer 16-bit scores, int indices): host built with frac_bits=0, oracle with 16 integer bits
LT=0; BP=$REPO/builds/$B/build_params.txt; [ -f $BP ] || BP=$REPO/builds/$(echo $B | sed -E "s/_f[0-9]+$//")/build_params.txt  # restamped copies
grep -q -- "-DLONG_TILE" $BP 2>/dev/null && LT=1
IB=$([ $LT = 1 ] && echo 16 || echo 12)
if [[ $B == *_e7* ]]; then
  SN=$([ $SCH = bin ] && echo 1 || echo 2)
  HOST=$REPO/host/bin/host_tbhbm_nb${NB}_L${L}_pe${PE}_s${SN}
  [ -x $HOST ] || $REPO/scripts/build_host_e7.sh $NB $L $PE $SN
elif grep -q -- "-DFAST_IO" $BP 2>/dev/null; then
  # dphls_fast -DFAST_IO build: block-major inputs, host/host_gl_fast.cpp built with -DFAST_IO
  if [ "$LT" = 1 ]; then
    HOST=$REPO/host/bin/host_gl_fast_nb${NB}_L${L}_lt
    [ -x $HOST ] || $REPO/scripts/build_host_fast.sh $NB $L 0 _lt -DLONG_TILE
  else
    HOST=$REPO/host/bin/host_gl_fast_nb${NB}_L${L}
    [ -x $HOST ] || $REPO/scripts/build_host_fast.sh $NB $L
  fi
else
  if [ "$LT" = 1 ]; then
    HOST=$REPO/host/bin/host_gl_nb${NB}_L${L}_lt
    [ -x $HOST ] || $REPO/scripts/build_host.sh $NB $L 0 _lt -DLONG_TILE
  else
    HOST=$REPO/host/bin/host_gl_nb${NB}_L${L}
    [ -x $HOST ] || $REPO/scripts/build_host.sh $NB $L
  fi
fi
RES=$REPO/results/${B}__${KIND}_n${N}_s${SEED}${RTAG:+_$RTAG}
mkdir -p $REPO/results
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
PY=\$HOME/programs/miniconda/bin/python3
W=/scratch/\$USER/tpack/run_\$\$; mkdir -p \$W; cd \$W
# dataset + oracle: cached per (kind, n, maxlen, seed), built before taking the card lock
C=$REPO/data/cache/${KIND}_n${N}_L${L}_s${SEED}_ib${IB}; mkdir -p \$C
( flock 8
  if [ ! -s \$C/oracle.txt ]; then
    \$PY $REPO/tools/nw_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o \$C/pairs.tmp && mv \$C/pairs.tmp \$C/pairs.txt
    \$PY $REPO/tools/nw_ref.py oracle \$C/pairs.txt -o \$C/oracle.tmp --int-bits $IB && mv \$C/oracle.tmp \$C/oracle.txt
  fi ) 8>\$C/.lock
cp \$C/pairs.txt pairs.txt; cp \$C/oracle.txt oracle.txt
exec 9>/tmp/\$USER-u50.lock; flock 9
# card must be idle: every CU IDLE and usage counters unchanged over 5 s
for attempt in \$(seq 1 120); do
  a=\$(xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>/dev/null | grep -E '^\s+[0-9]+\s' || true)
  sleep 5
  b=\$(xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>/dev/null | grep -E '^\s+[0-9]+\s' || true)
  if [ "\$a" = "\$b" ] && { [ -z "\$b" ] || ! echo "\$b" | grep -qv IDLE; }; then break; fi
  echo "card busy, waiting (\$attempt)"; sleep 55
done
if [ "${POWER:-0}" = "1" ]; then
  ( while true; do echo "\$(date +%s.%N) \$(xbutil examine -d 0000:02:00.1 -r electrical 2>/dev/null | awk '/^  Power  /{print \$3}')"; sleep 1; done ) > power.txt &
  SAMPLER=\$!
fi
${HOST_CU_TIMES:+env HOST_CU_TIMES=1 }$HOST --xclbin $XCL --pairs pairs.txt --out kernel.txt --nk $NK $HARGS > host.json
[ -n "\${SAMPLER:-}" ] && kill \$SAMPLER || true
\$PY $REPO/tools/nw_ref.py compare oracle.txt kernel.txt > compare.txt || true
cat compare.txt | head -3
\$PY - <<PYEOF
import json,re
h=json.load(open("host.json")); c=open("compare.txt").read()
m=re.search(r"pairs=(\d+) kernel_lines=(\d+) mismatches=(\d+) oracle_wrapped=(\d+)",c)
h.update(build="$B",kind="$KIND",seed=$SEED,pairs_checked=int(m.group(1)),mismatches=int(m.group(3)),oracle_wrapped=int(m.group(4)),
         host_args="$HARGS",xclbin="$XCL")
import os
if os.path.exists("power.txt") and "sustain_start_epoch" in h:
    smp=[tuple(map(float,l.split())) for l in open("power.txt") if len(l.split())==2]
    win=[w for t,w in smp if h["sustain_start_epoch"]+2<=t<=h["sustain_end_epoch"]]
    idle=[w for t,w in smp if t<h["sustain_start_epoch"]-1]
    if win:
        win.sort(); h["power_samples"]=len(win); h["power_w_median"]=win[len(win)//2]; h["power_w_mean"]=sum(win)/len(win)
        h["aligns_per_joule"]=h["sustain_aligns_per_s"]/h["power_w_mean"]
    if idle: h["power_w_pre_median"]=sorted(idle)[len(idle)//2]
json.dump(h,open("$RES.json","w"),indent=1); print(json.dumps({k:h[k] for k in ("aligns_per_s_kernel","aligns_per_s_e2e","mismatches","pairs_checked")}))
PYEOF
if ! grep -q "mismatches=0" compare.txt; then cp kernel.txt $RES.kernel.txt; cp compare.txt $RES.compare.txt; fi
cd /; rm -rf \$W
REMOTE
