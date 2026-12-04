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
HOST=$REPO/host/bin/host_tp_nb${NB}_L${L}_lt
[ -x $HOST ] || $REPO/scripts/build_host_tp.sh $NB $L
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
trap 'cd /; rm -rf \$W; [ -n "\${SAMPLER:-}" ] && kill \$SAMPLER 2>/dev/null || true' EXIT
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
fi
${HOST_CU_TIMES:+env HOST_CU_TIMES=1 }$HOST --xclbin $XCL --pairs pairs.txt --out kernel.txt --nk $NK $PA $HARGS > host.json
if [ -n "\${SAMPLER:-}" ]; then kill \$SAMPLER || true; wait \$SAMPLER 2>/dev/null || true; SAMPLER=; fi
exec 9>&-   # release the card before the (slow, CPU-only) check
cp host.json $RES.host.txt; cp kernel.txt $RES.kernel.txt; [ -f power.txt ] && cp power.txt $RES.power.txt  # survive a comparator failure
$CMP > compare.txt || true
head -3 compare.txt
\$PY - <<PYEOF
import json,re,os
h=json.load(open("host.json")); c=open("compare.txt").read()
m=re.search(r"pairs=(\d+) compared=(\d+) overflow_excluded=(\d+) ub_endcell=(\d+).*?missing=(\d+) exact_match=(\d+) optimal_path=(\d+) mismatches=(\d+)",c)
if m is None:
    h.update(pairs_checked=0,mismatches=-1,oracle_error=c[-2000:])
else:
    h.update(pairs_checked=int(m.group(2)),mismatches=int(m.group(8))+int(m.group(5)),overflow_excluded=int(m.group(3)),
             ub_endcell=int(m.group(4)),exact_match=int(m.group(6)),optimal_path=int(m.group(7)),
             oracle_summary=c.splitlines()[0][:400],oracle="tp_ref.py check --int-bits 16 (ub-state mm)")
h.update(build="$B",kind="$KIND",seed=$SEED,host_args="$PA $HARGS",xclbin="$XCL",packed="$PACKED")
if os.path.exists("power.txt") and "sustain_start_epoch" in h:
    smp=[tuple(map(float,l.split())) for l in open("power.txt") if len(l.split())==2]
    win=[w for t,w in smp if h["sustain_start_epoch"]+2<=t<=h["sustain_end_epoch"]]
    idle=[w for t,w in smp if t<h["sustain_start_epoch"]-1]
    if win:
        win.sort(); h["power_samples"]=len(win); h["power_w_median"]=win[len(win)//2]; h["power_w_mean"]=sum(win)/len(win)
        h["aligns_per_joule"]=h["sustain_aligns_per_s"]/h["power_w_mean"]
    if idle: h["power_w_pre_median"]=sorted(idle)[len(idle)//2]
json.dump(h,open("$RES.json","w"),indent=1); print(json.dumps({k:h.get(k) for k in ("aligns_per_s_kernel","aligns_per_s_e2e","sustain_aligns_per_s","power_w_mean","aligns_per_joule","mismatches","pairs_checked","overflow_excluded","ub_endcell")}))
PYEOF
rm -f $RES.host.txt $RES.power.txt
if [ "\$(\$PY -c "import json;print(json.load(open('$RES.json'))['mismatches'])")" != 0 ]; then cp compare.txt $RES.compare.txt
elif [ "${KEEP_KERNEL:-0}" = 1 ]; then gzip -f $RES.kernel.txt
else rm -f $RES.kernel.txt; fi
REMOTE
