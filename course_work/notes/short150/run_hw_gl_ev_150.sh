#!/bin/bash
# notes/short150 copy of scripts/run_hw_gl_ev_short.sh: datasets at DATA_L (default 150) instead of the build L (I/O layout length).
# run_hw_gl_ev_short.sh (2026-10-16): scripts/run_hw_gl_ev.sh for SHORT (non-LONG_TILE, e.g. L256) gl_* builds: nw_ref oracle
# with --int-bits 12 (cache data/cache/<kind>_n<N>_L<L>_s<seed>_ib12, shared with run_hw.sh), default hosts
# host/bin/host_gl_fast_evloop_nb<NB>_L<L> (FAST_IO) / host_gl_evloop_nb<NB>_L<L> (scripts/build_host_gl_evloop_short.sh).
# Everything else is unchanged. Original header follows.
# run_hw_gl_ev.sh (2026-10-15): copy of scripts/run_hw_fast.sh (same dataset cache, nw_ref oracle, card lock, idle
# check, 1 s xbutil power sampler, JSON) for global-linear gl_* LONG_TILE builds, plus:
#   HOST_BIN=<path>  host binary (default: the event-loop host host/bin/host_gl_fast_evloop_nb<NB>_L<L>_lt for -DFAST_IO
#                    builds, host/bin/host_gl_evloop_nb<NB>_L<L>_lt otherwise; built by scripts/build_host_gl_evloop.sh)
#   IDLE_PRE=<s>     with POWER=1: sample board power for this many seconds before the host starts (card idle, holding
#                    whatever xclbin was loaded last) -> JSON power_w_idle_preload_median. If the host is given
#                    --idle-wait S, the samples in its idle window (this xclbin loaded, BOs synced, CUs idle) give
#                    power_w_idle_loaded_median / _mean.
#   KEEP_KERNEL=1    keep results/<run>.kernel.txt.gz; REF_KERNEL=<.kernel.txt.gz> of an oracle-checked run on the same
#                    pairs: if byte-identical the oracle compare is skipped (JSON oracle = "identical to ...").
#   the host's stderr (HOST_CU_TIMES=1 per-pass CU finish times) is kept as results/<run>.cutimes.txt; node08 load and
#   top processes before/after the host are kept as results/<run>.load.txt; xbutil dynamic-regions before the run is
#   appended to the load file.
# Usage: scripts/run_hw_gl_ev.sh <build_name> <kind: mix|full|edge> <npairs> <seed> [run_tag] [extra host args...]
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; KIND=$2; N=$3; SEED=$4; RTAG=${5:-}; shift 5 || shift $#; HARGS="$*"
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/'); NK=$(echo $B | sed -E 's/.*_nk([0-9]+)_.*/\1/'); L=$(echo $B | sed -E 's/.*_L([0-9]+).*/\1/')
DL=${DATA_L:-150}  # short150: dataset maxlen (the build's L is the I/O layout length, e.g. 192; engine PE 160)
XCL=$(ls $REPO/builds/$B/*.xclbin | grep -v link | head -1)
[ -f "$XCL" ] || { echo "no xclbin in builds/$B"; exit 3; }
BP=$REPO/builds/$B/build_params.txt
grep -q -- "-DLONG_TILE" $BP && { echo "LONG_TILE build: use scripts/run_hw_gl_ev.sh"; exit 3; }
IB=12
if grep -q -- "-DFAST_IO" $BP; then DEF=$REPO/host/bin/host_gl_fast_evloop_nb${NB}_L${L}; else DEF=$REPO/host/bin/host_gl_evloop_nb${NB}_L${L}; fi
HOST=${HOST_BIN:-$DEF}
[ -x $HOST ] || { echo "host binary $HOST missing"; exit 3; }
RES=$REPO/results/${B}__${KIND}_n${N}_s${SEED}${RTAG:+_$RTAG}
mkdir -p $REPO/results
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
PY=\$HOME/programs/miniconda/bin/python3
W=/scratch/\$USER/tpack/rungls_\$\$; mkdir -p \$W; cd \$W
trap 'cd /; rm -rf \$W; [ -n "\${SAMPLER:-}" ] && kill \$SAMPLER 2>/dev/null || true' EXIT
C=$REPO/data/cache/${KIND}_n${N}_L${DL}_s${SEED}_ib${IB}; mkdir -p \$C
( flock 8
  if [ ! -s \$C/oracle.txt ]; then
    \$PY $REPO/tools/nw_ref.py gen --kind $KIND --n $N --maxlen $DL --seed $SEED -o \$C/pairs.tmp && mv \$C/pairs.tmp \$C/pairs.txt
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
{ echo "pre \$(date +%T) \$(cat /proc/loadavg)"; ps -eo user,pcpu,etime,comm --sort=-pcpu | head -8 || true;
  xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>/dev/null | head -30 || true; } > load.txt
if [ "${POWER:-0}" = "1" ]; then
  ( while true; do echo "\$(date +%s.%N) \$(xbutil examine -d 0000:02:00.1 -r electrical 2>/dev/null | awk '/^  Power  /{print \$3}')"; sleep 1; done ) > power.txt &
  SAMPLER=\$!
  HSTART=\$(date +%s.%N); sleep ${IDLE_PRE:-0}; HSTART=\$(date +%s.%N)
fi
${HOST_CU_TIMES:+env HOST_CU_TIMES=1 }$HOST --xclbin $XCL --pairs pairs.txt --out kernel.txt --nk $NK $HARGS > host.json 2> host.err || { cat host.err; exit 4; }
cp host.err $RES.cutimes.txt
{ echo "post \$(date +%T) \$(cat /proc/loadavg)"; ps -eo user,pcpu,etime,comm --sort=-pcpu | head -8 || true; } >> load.txt; cp load.txt $RES.load.txt
if [ -n "\${SAMPLER:-}" ]; then kill \$SAMPLER || true; wait \$SAMPLER 2>/dev/null || true; SAMPLER=; fi
exec 9>&-
[ -f power.txt ] && cp power.txt $RES.power.txt
if [ -n "${REF_KERNEL:-}" ] && [ -f "${REF_KERNEL:-}" ] && zcat ${REF_KERNEL:-} | cmp -s - kernel.txt; then
  echo "REFIDENT lines=\$(wc -l < kernel.txt) ref=${REF_KERNEL:-}" > compare.txt
else \$PY $REPO/tools/nw_ref.py compare oracle.txt kernel.txt > compare.txt || true; fi
head -3 compare.txt
\$PY - <<PYEOF
import json,re,os
h=json.load(open("host.json")); c=open("compare.txt").read()
if c.startswith("REFIDENT"):
    h.update(pairs_checked=int(re.search(r"lines=(\d+)",c).group(1)),mismatches=0,oracle_wrapped=0,oracle="byte-identical to "+c.split("ref=")[1].strip()+" (nw_ref-checked)")
else:
    m=re.search(r"pairs=(\d+) kernel_lines=(\d+) mismatches=(\d+) oracle_wrapped=(\d+)",c)
    if m is None: h.update(pairs_checked=0,mismatches=-1,oracle_error=c[-2000:])
    else: h.update(pairs_checked=int(m.group(1)),mismatches=int(m.group(3)),oracle_wrapped=int(m.group(4)),oracle="nw_ref.py compare")
h.update(build="$B",kind="$KIND",seed=$SEED,host_args="$HARGS",xclbin="$XCL",host_bin="$HOST")
if os.path.exists("power.txt"):
    smp=[tuple(map(float,l.split())) for l in open("power.txt") if len(l.split())==2]
    hstart=float("\${HSTART:-0}")
    pre=[w for t,w in smp if t<hstart]
    if pre: pre.sort(); h["power_idle_preload_samples"]=len(pre); h["power_w_idle_preload_median"]=pre[len(pre)//2]
    if "idle_start_epoch" in h:
        il=[w for t,w in smp if h["idle_start_epoch"]+2<=t<=h["idle_end_epoch"]]
        if il: il.sort(); h["power_idle_loaded_samples"]=len(il); h["power_w_idle_loaded_median"]=il[len(il)//2]; h["power_w_idle_loaded_mean"]=sum(il)/len(il)
    if "sustain_start_epoch" in h:
        win=[w for t,w in smp if h["sustain_start_epoch"]+2<=t<=h["sustain_end_epoch"]]
        idle=[w for t,w in smp if t<h["sustain_start_epoch"]-1]
        if win:
            win.sort(); h["power_samples"]=len(win); h["power_w_median"]=win[len(win)//2]; h["power_w_mean"]=sum(win)/len(win)
            h["aligns_per_joule"]=h["sustain_aligns_per_s"]/h["power_w_mean"]
        if idle: h["power_w_pre_median"]=sorted(idle)[len(idle)//2]
json.dump(h,open("$RES.json","w"),indent=1)
print(json.dumps({k:h.get(k) for k in ("aligns_per_s_kernel","aligns_per_s_e2e","sustain_aligns_per_s","power_w_mean","power_w_idle_loaded_median","power_w_idle_preload_median","aligns_per_joule","mismatches","pairs_checked")}))
PYEOF
if [ "\$(\$PY -c "import json;print(json.load(open('$RES.json'))['mismatches'])")" != 0 ]; then cp kernel.txt $RES.kernel.txt; cp compare.txt $RES.compare.txt
elif [ "${KEEP_KERNEL:-0}" = 1 ]; then cp kernel.txt $RES.kernel.txt; gzip -f $RES.kernel.txt; fi
REMOTE
