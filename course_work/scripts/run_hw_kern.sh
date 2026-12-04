#!/bin/bash
# Run one hardware experiment for the follow-up kernels (Smith-Waterman local_linear = sl_*, global_affine = ga_*)
# on node08 (U50 @ 0000:02:00.1). Same flow, lock, idle check, power sampling and JSON as scripts/run_hw.sh
# (which is global-linear only); differs in host binary (host/host_kern.cpp) and oracle/comparator:
#   sl_: tools/sw_ref.py gen/oracle (--pe PE, --tie dphls = stock tie convention; SW_ORIGIN=2 is bit-exact with it)
#        + compare --ignore-score (no -DSCORED in hw builds) on (tb_i, tb_j, stream)
#   ga_: tools/affine_ref.py gen + check (exact line match incl. AL_NULL + tie-independent optimal-path check)
# Usage: scripts/run_hw_kern.sh <build_name> <kind: mix|full|pbsim|edge|sw|affedge> <npairs> <seed> [run_tag] [extra host args...]
# Env: PEN  sl: "match mismatch gap" (default "2 -3 -1"); ga: "match mismatch open extend" (default "2 -3 -2 -1")
#      POWER=1 (1 s xbutil electrical sampling over the host's --duration phase)
# Produces results/<build_name>__<kind>_n<npairs>_s<seed>[_tag].json (+ .kernel.txt/.compare.txt only on mismatch)
set -eo pipefail
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
B=$1; KIND=$2; N=$3; SEED=$4; RTAG=${5:-}; shift 5 || shift $#; HARGS="$*"
KP=${B%%_*}
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/'); NK=$(echo $B | sed -E 's/.*_nk([0-9]+)_.*/\1/'); L=$(echo $B | sed -E 's/.*_L([0-9]+).*/\1/')
PE=$(echo $B | sed -E 's/.*_pe([0-9]+)_.*/\1/')
XCL=$(ls $REPO/builds/$B/*.xclbin | grep -v link | head -1)
[ -f "$XCL" ] || { echo "no xclbin in builds/$B"; exit 3; }
BP=$REPO/builds/$B/build_params.txt; [ -f $BP ] || BP=$REPO/builds/$(echo $B | sed -E "s/_f[0-9]+$//")/build_params.txt
grep -q -- "-DLONG_TILE" $BP || { echo "only LONG_TILE builds are supported (host built with int idx, frac 0)"; exit 3; }
IB=16
HOST=$REPO/host/bin/host_${KP}_nb${NB}_L${L}_lt
[ -x $HOST ] || $REPO/scripts/build_host_kern.sh $KP $NB $L
case $KP in
  sl) PEN=${PEN:-"2 -3 -1"}; read -r PM PX PG <<< "$PEN"; PA="--match $PM --mismatch $PX --gap $PG"
      PTAG="p${PM}_${PX}_${PG}"
      GEN="\$PY $REPO/tools/sw_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o \$C/pairs.tmp"
      ORA="\$PY $REPO/tools/sw_ref.py oracle \$C/pairs.txt -o \$C/oracle.tmp --pe $PE --tie dphls --match $PM --mismatch $PX --gap $PG --int-bits $IB"
      CMP="\$PY $REPO/tools/sw_ref.py compare oracle.txt kernel.txt --ignore-score"
      CDIR=sl_${KIND}_n${N}_L${L}_s${SEED}_pe${PE}_${PTAG} ;;
  ga) PEN=${PEN:-"2 -3 -2 -1"}; read -r PM PX PO PX2 <<< "$PEN"; PA="--match $PM --mismatch $PX --open $PO --extend $PX2"
      PTAG="p${PM}_${PX}_${PO}_${PX2}"
      GEN="\$PY $REPO/tools/affine_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o \$C/pairs.tmp"
      ORA=true
      CMP="\$PY $REPO/tools/affine_ref.py check pairs.txt kernel.txt --maxlen $L --match $PM --mismatch $PX --open $PO --extend $PX2 --int-bits $IB"
      CDIR=ga_${KIND}_n${N}_L${L}_s${SEED} ;;
  *) echo "build must start with sl_ or ga_ (use scripts/run_hw.sh for gl_)"; exit 2;;
esac
RES=$REPO/results/${B}__${KIND}_n${N}_s${SEED}${RTAG:+_$RTAG}
mkdir -p $REPO/results
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
PY=\$HOME/programs/miniconda/bin/python3
W=/scratch/\$USER/tpack/runk_\$\$; mkdir -p \$W; cd \$W
trap 'cd /; rm -rf \$W; [ -n "\${SAMPLER:-}" ] && kill \$SAMPLER 2>/dev/null || true' EXIT
# dataset (+ SW oracle): cached per (kernel, kind, n, maxlen, seed[, pe, penalties]); built before taking the card lock
C=$REPO/data/cache/$CDIR; mkdir -p \$C
( flock 8
  if [ ! -s \$C/pairs.txt ]; then $GEN && mv \$C/pairs.tmp \$C/pairs.txt; fi
  if [ "$KP" = sl ] && [ ! -s \$C/oracle.txt ]; then $ORA > \$C/oracle_stats.txt && mv \$C/oracle.tmp \$C/oracle.txt; fi
) 8>\$C/.lock
cp \$C/pairs.txt pairs.txt; [ "$KP" = sl ] && cp \$C/oracle.txt oracle.txt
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
if "$KP"=="sl":
    m=re.search(r"pairs=(\d+) other_lines=(\d+) mismatches=(\d+)",c)
    h.update(pairs_checked=int(m.group(1)),mismatches=int(m.group(3)),oracle="sw_ref.py --tie dphls --pe $PE (score ignored)")
else:
    m=re.search(r"pairs=(\d+) compared=(\d+) overflow_excluded=(\d+) missing=(\d+) exact_match=(\d+) optimal_path=(\d+) mismatches=(\d+) null_steps=(\d+)",c)
    h.update(pairs_checked=int(m.group(2)),mismatches=int(m.group(7))+int(m.group(4)),overflow_excluded=int(m.group(3)),
             exact_match=int(m.group(5)),optimal_path=int(m.group(6)),null_steps=int(m.group(8)),oracle="affine_ref.py check")
h.update(build="$B",kind="$KIND",seed=$SEED,host_args="$PA $HARGS",xclbin="$XCL")
if os.path.exists("power.txt") and "sustain_start_epoch" in h:
    smp=[tuple(map(float,l.split())) for l in open("power.txt") if len(l.split())==2]
    win=[w for t,w in smp if h["sustain_start_epoch"]+2<=t<=h["sustain_end_epoch"]]
    idle=[w for t,w in smp if t<h["sustain_start_epoch"]-1]
    if win:
        win.sort(); h["power_samples"]=len(win); h["power_w_median"]=win[len(win)//2]; h["power_w_mean"]=sum(win)/len(win)
        h["aligns_per_joule"]=h["sustain_aligns_per_s"]/h["power_w_mean"]
    if idle: h["power_w_pre_median"]=sorted(idle)[len(idle)//2]
json.dump(h,open("$RES.json","w"),indent=1); print(json.dumps({k:h.get(k) for k in ("aligns_per_s_kernel","aligns_per_s_e2e","sustain_aligns_per_s","power_w_mean","aligns_per_joule","mismatches","pairs_checked")}))
PYEOF
rm -f $RES.host.txt $RES.power.txt
if [ "\$(\$PY -c "import json;print(json.load(open('$RES.json'))['mismatches'])")" != 0 ]; then cp compare.txt $RES.compare.txt; else rm -f $RES.kernel.txt; fi
REMOTE
