#!/bin/bash
# Run one hardware experiment for the two-piece affine kernel (dphls_tp global_two_piece_affine, tp_* builds) on node08
# (U50 @ 0000:02:00.1). Same flow, card lock, idle check, power sampling and JSON as scripts/run_hw_kern.sh; differs in
#   host   = host/bin/host_tp_nb<NB>_L<L>_lt (host/host_tp.cpp: 7-penalty struct, --packed none|sep|r39 admission check
#            from dphls_tp/include/tp_host_check.h; layout derived from the build's build_params.txt);
#   oracle = tools/tp_ref.py check --int-bits 16 (exact line incl. AL_NULL + tie-independent optimal-path check;
#            stream-buffer-overflow pairs excluded, as in notes/twopiece/RESULTS.md §2).
# Kinds: mix|full|pbsim|edge|affedge reuse the ga_ data caches (tp_ref gen delegates to affine_ref.generate with the
#        same arguments), tpedge|tpadv (two-piece FSM edge/adversarial pairs) are cached as tp_<kind>_...
# Usage: scripts/run_hw_tp.sh <build_name> <kind> <npairs> <seed> [run_tag] [extra host args...]
# Env: PEN "match mismatch open extend long_open long_extend" (default minimap2 map-ont "2 -4 -4 -2 -24 -1")
#      POWER=1 (1 s xbutil electrical sampling over the host's --duration phase)
#      KEEP_KERNEL=1 keep results/<run>.kernel.txt.gz even on success (layout-vs-layout comparison of hardware outputs)
# Produces results/<build_name>__<kind>_n<npairs>_s<seed>[_tag].json (+ .kernel.txt/.compare.txt on mismatch)
#
# run_hw_tp2.sh (2026-10-15): copy of run_hw_tp.sh (unchanged flow, lock, idle check, oracle, JSON) plus
#   HOST_BIN=<path>    host binary to run (default host/bin/host_tp_nb<NB>_L<L>_lt, as run_hw_tp.sh);
#   HOST_PREFIX="..."  command prefix for the host, e.g. "taskset -c 1-9" (recorded in the JSON as host_prefix);
#   the host's stderr (HOST_CU_TIMES=1 per-CU completion lines) is kept as results/<run>.cutimes.txt;
#   REF_KERNEL=<file.kernel.txt.gz> of an earlier tp_ref-checked run on the same pairs/scoring: if the new kernel.txt is
#     byte-identical to it the slow tp_ref check is skipped (JSON oracle = "identical to ..."), otherwise tp_ref runs;
#   node08 /proc/loadavg + top CPU users are recorded before and after the host run (results/<run>.load.txt).
# run_hw_tp3.sh: run_hw_tp2.sh plus a thread sampler during the host run (every 10 s: threads above 20 % CPU with the
#   CPU they last ran on, ps -eLo psr), kept as results/<run>.psr.txt (shows the xocl per-CU polling kthreads).
#
# run_hw_tp_ev.sh (2026-10-19, notes/affine_tp_fast/RESULTS.md): copy of run_hw_tp3.sh (same flow, lock, idle check,
#   tp_ref oracle, JSON) plus, as scripts/run_hw_kern_lp3.sh: default host host/bin/host_tp_evloop_idle_nb<NB>_L<L>_lt
#   (host_tp_evloop.cpp + --idle-wait); IDLE_PRE=<s> with POWER=1 samples board power before the host starts ->
#   power_w_idle_preload_median; with the host's --idle-wait S the samples in its idle window ->
#   power_w_idle_loaded_median / _mean; xbutil dynamic-regions before the run appended to results/<run>.load.txt.
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; KIND=$2; N=$3; SEED=$4; RTAG=${5:-}; shift 5 || shift $#; HARGS="$*"
KP=${B%%_*}
[ "$KP" = tp ] || { echo "build must start with tp_"; exit 2; }
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/'); NK=$(echo $B | sed -E 's/.*_nk([0-9]+)_.*/\1/'); L=$(echo $B | sed -E 's/.*_L([0-9]+).*/\1/')
XCL=$(ls $REPO/builds/$B/*.xclbin | grep -v link | head -1)
[ -f "$XCL" ] || { echo "no xclbin in builds/$B"; exit 3; }
BP=$REPO/builds/$B/build_params.txt; [ -f $BP ] || BP=$REPO/builds/$(echo $B | sed -E "s/_f[0-9]+$//")/build_params.txt
grep -q -- "-DLONG_TILE" $BP || { echo "only LONG_TILE builds are supported"; exit 3; }
if grep -q -- "-DTB_SCHEME=2" $BP; then
  if grep -qE -- "-DTP_SEP(=1)?( |$)" $BP; then PACKED=sep; else PACKED=r39; fi
else PACKED=none; fi
HOST=${HOST_BIN:-$REPO/host/bin/host_tp_evloop_idle_nb${NB}_L${L}_lt}
[ -x $HOST ] || { echo "host binary $HOST missing"; exit 3; }
PEN=${PEN:-"2 -4 -4 -2 -24 -1"}; read -r PM PX PO PE2 PLO PLE <<< "$PEN"
PA="--match $PM --mismatch $PX --open $PO --extend $PE2 --long-open $PLO --long-extend $PLE --packed $PACKED"
case $KIND in
  mix|full|pbsim|edge|affedge) CDIR=ga_${KIND}_n${N}_L${L}_s${SEED} ;;
  tpedge|tpadv) CDIR=tp_${KIND}_n${N}_L${L}_s${SEED} ;;
  *) echo "kind must be mix|full|pbsim|edge|affedge|tpedge|tpadv"; exit 2;;
esac
GEN="\$PY $REPO/tools/tp_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o \$C/pairs.tmp"
CMP="nice -n 5 \$PY $REPO/tools/tp_ref.py check pairs.txt kernel.txt --maxlen $L --pen $PM,$PX,$PO,$PE2,$PLO,$PLE --int-bits 16"
RES=$REPO/results/${B}__${KIND}_n${N}_s${SEED}${RTAG:+_$RTAG}
mkdir -p $REPO/results
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
PY=\$HOME/programs/miniconda/bin/python3
W=/scratch/\$USER/tpack/runtp_\$\$; mkdir -p \$W; cd \$W
trap 'cd /; rm -rf \$W; [ -n "\${SAMPLER:-}" ] && kill \$SAMPLER 2>/dev/null; [ -n "\${PSRS:-}" ] && kill \$PSRS 2>/dev/null || true' EXIT
C=$REPO/data/cache/$CDIR; mkdir -p \$C
( flock 8
  if [ ! -s \$C/pairs.txt ]; then $GEN && mv \$C/pairs.tmp \$C/pairs.txt; fi
) 8>\$C/.lock
cp \$C/pairs.txt pairs.txt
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
  HSTART=\$(date +%s.%N); sleep ${IDLE_PRE:-0}; HSTART=\$(date +%s.%N)
fi
( sleep 3; while true; do echo "t \$(date +%T)"; ps -eLo pid,tid,psr,pcpu,comm --sort=-pcpu | awk 'NR==1||\$4>20' | head -24 || true; sleep 10; done ) > psr.txt 2>&1 &
PSRS=\$!
{ echo "pre \$(date +%T) \$(cat /proc/loadavg)"; ps -eo user,pcpu,etime,comm --sort=-pcpu | head -6 || true;
  xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>/dev/null | head -30 || true; } > load.txt
${HOST_CU_TIMES:+env HOST_CU_TIMES=1 }${HOST_PREFIX:-} $HOST --xclbin $XCL --pairs pairs.txt --out kernel.txt --nk $NK $PA $HARGS > host.json 2> host.err || { cat host.err; exit 4; }
cat host.err >&2; cp host.err $RES.cutimes.txt
{ echo "post \$(date +%T) \$(cat /proc/loadavg)"; ps -eo user,pcpu,etime,comm --sort=-pcpu | head -6 || true; } >> load.txt; cp load.txt $RES.load.txt
kill \$PSRS 2>/dev/null || true; wait \$PSRS 2>/dev/null || true; cp psr.txt $RES.psr.txt
if [ -n "\${SAMPLER:-}" ]; then kill \$SAMPLER || true; wait \$SAMPLER 2>/dev/null || true; SAMPLER=; fi
exec 9>&-   # release the card before the (slow, CPU-only) check
cp host.json $RES.host.txt; cp kernel.txt $RES.kernel.txt; [ -f power.txt ] && cp power.txt $RES.power.txt  # survive a comparator failure
if [ -n "${REF_KERNEL:-}" ] && [ -f "${REF_KERNEL:-}" ] && zcat ${REF_KERNEL:-} | cmp -s - kernel.txt; then
  echo "REFIDENT lines=\$(wc -l < kernel.txt) ref=${REF_KERNEL:-}" > compare.txt
else $CMP > compare.txt || true; fi
head -3 compare.txt
\$PY - <<PYEOF
import json,re,os
h=json.load(open("host.json")); c=open("compare.txt").read()
m=re.search(r"pairs=(\d+) compared=(\d+) overflow_excluded=(\d+) ub_endcell=(\d+).*?missing=(\d+) exact_match=(\d+) optimal_path=(\d+) mismatches=(\d+)",c)
if c.startswith("REFIDENT"):
    h.update(pairs_checked=int(re.search(r"lines=(\d+)",c).group(1)),mismatches=0,oracle="byte-identical to "+c.split("ref=")[1].strip()+" (tp_ref-checked)")
elif m is None:
    h.update(pairs_checked=0,mismatches=-1,oracle_error=c[-2000:])
else:
    h.update(pairs_checked=int(m.group(2)),mismatches=int(m.group(8))+int(m.group(5)),overflow_excluded=int(m.group(3)),
             ub_endcell=int(m.group(4)),exact_match=int(m.group(6)),optimal_path=int(m.group(7)),
             oracle_summary=c.splitlines()[0][:400],oracle="tp_ref.py check --int-bits 16 (ub-state mm)")
h.update(build="$B",kind="$KIND",seed=$SEED,host_args="$PA $HARGS",xclbin="$XCL",packed="$PACKED",host_bin="$HOST",host_prefix="${HOST_PREFIX:-}")
if os.path.exists("power.txt"):
    smp=[tuple(map(float,l.split())) for l in open("power.txt") if len(l.split())==2]
    hstart=float("\${HSTART:-0}")
    pre=[w for t,w in smp if t<hstart]
    if pre: pre.sort(); h["power_idle_preload_samples"]=len(pre); h["power_w_idle_preload_median"]=pre[len(pre)//2]
    if "idle_start_epoch" in h:
        il=[w for t,w in smp if h["idle_start_epoch"]+2<=t<=h["idle_end_epoch"]]
        if il: il.sort(); h["power_idle_loaded_samples"]=len(il); h["power_w_idle_loaded_median"]=il[len(il)//2]; h["power_w_idle_loaded_mean"]=sum(il)/len(il)
if os.path.exists("power.txt") and "sustain_start_epoch" in h:
    win=[w for t,w in smp if h["sustain_start_epoch"]+2<=t<=h["sustain_end_epoch"]]
    idle=[w for t,w in smp if t<h["sustain_start_epoch"]-1]
    if win:
        win.sort(); h["power_samples"]=len(win); h["power_w_median"]=win[len(win)//2]; h["power_w_mean"]=sum(win)/len(win)
        h["aligns_per_joule"]=h["sustain_aligns_per_s"]/h["power_w_mean"]
    if idle: h["power_w_pre_median"]=sorted(idle)[len(idle)//2]
json.dump(h,open("$RES.json","w"),indent=1); print(json.dumps({k:h.get(k) for k in ("aligns_per_s_kernel","aligns_per_s_e2e","sustain_aligns_per_s","power_w_mean","power_w_idle_loaded_median","power_w_idle_preload_median","aligns_per_joule","mismatches","pairs_checked","overflow_excluded","ub_endcell")}))
PYEOF
rm -f $RES.host.txt $RES.power.txt
if [ "\$(\$PY -c "import json;print(json.load(open('$RES.json'))['mismatches'])")" != 0 ]; then cp compare.txt $RES.compare.txt
elif [ "${KEEP_KERNEL:-0}" = 1 ]; then gzip -f $RES.kernel.txt
else rm -f $RES.kernel.txt; fi
REMOTE
