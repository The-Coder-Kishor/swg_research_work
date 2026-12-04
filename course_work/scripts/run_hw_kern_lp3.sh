#!/bin/bash
# LP-affine variant of scripts/run_hw_kern.sh (ga_ builds with -DTB_LP=1, e.g. ga_r3_pe128_nb1_nk1_L2048_lp16k).
# Same node08 flow (ssh, /tmp/$USER-u50.lock flock, xbutil idle check, POWER=1 sampler, JSON), but
#   host  = host/bin/host_galp_nb<NB>_L<L>_lt (host/host_kern_lp.cpp: Z-overflow sentinel -> bit-exact CPU fallback;
#           the kernel.txt it writes is the MERGED output, so affine_ref check validates kernel + fallback together);
#   kinds = affine_ref.py kinds (mix|full|pbsim|edge|affedge; same data cache dirs as run_hw_kern.sh) plus the LP
#           campaign kinds of kernels_cmp/lp_aff/gen_pairs.py (repeat|adv|shortlast|random|e5|e10|e15|pbsim30|sv200;
#           cache dir ga_lp_<kind>_...);
#   the flagged pairs' raw kernel lines are kept as results/<run>.ovf.txt; JSON gets overflow/fallback fields.
# Usage: scripts/run_hw_kern_lp.sh <build_name> <kind> <npairs> <seed> [run_tag] [extra host args...]
# Env: PEN "match mismatch open extend" (default "2 -3 -2 -1"), POWER=1
#
# run_hw_kern_lp2.sh (2026-10-15): copy of run_hw_kern_lp.sh (same flow, lock, idle check, oracle, JSON) plus
#   HOST_BIN=<path> host binary (default host/bin/host_galp_ovl_nb<NB>_L<L>_lt = host/host_kern_lp_overlap.cpp);
#   HOST_PREFIX="..." command prefix; host stderr kept as results/<run>.cutimes.txt; node08 load as results/<run>.load.txt;
#   the JSON "mismatches" also counts the host's own fb_verify_mismatches, overlap_detect_mismatch and fb_missing.
#   plus a thread sampler during the host run (every 10 s, threads above 20 % CPU with ps -eLo psr) -> results/<run>.psr.txt.
#
# run_hw_kern_lp3.sh (2026-10-16): copy of run_hw_kern_lp2.sh (same flow, lock, idle check, affine_ref oracle, JSON) plus,
#   as scripts/run_hw_gl_ev.sh: default host host/bin/host_galp_ovl_idle_nb<NB>_L<L>_lt (host_kern_lp_overlap.cpp +
#   --idle-wait); IDLE_PRE=<s> with POWER=1 samples board power before the host starts -> power_w_idle_preload_median;
#   with the host's --idle-wait S the samples in its idle window -> power_w_idle_loaded_median / _mean; xbutil
#   dynamic-regions before the run appended to results/<run>.load.txt.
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
HOST=${HOST_BIN:-$REPO/host/bin/host_galp_ovl_idle_nb${NB}_L${L}_lt}
[ -x $HOST ] || { echo "host binary $HOST missing"; exit 3; }
[ "$KP" = ga ] || { echo "LP runner is for ga_ builds only"; exit 2; }
grep -q -- "-DTB_LP=1" $BP || echo "WARNING: build_params has no -DTB_LP=1 (non-LP build; fallback never triggers)"
case $KP in
  sl) PEN=${PEN:-"2 -3 -1"}; read -r PM PX PG <<< "$PEN"; PA="--match $PM --mismatch $PX --gap $PG"
      PTAG="p${PM}_${PX}_${PG}"
      GEN="\$PY $REPO/tools/sw_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o \$C/pairs.tmp"
      ORA="\$PY $REPO/tools/sw_ref.py oracle \$C/pairs.txt -o \$C/oracle.tmp --pe $PE --tie dphls --match $PM --mismatch $PX --gap $PG --int-bits $IB"
      CMP="\$PY $REPO/tools/sw_ref.py compare oracle.txt kernel.txt --ignore-score"
      CDIR=sl_${KIND}_n${N}_L${L}_s${SEED}_pe${PE}_${PTAG} ;;
  ga) PEN=${PEN:-"2 -3 -2 -1"}; read -r PM PX PO PX2 <<< "$PEN"; PA="--match $PM --mismatch $PX --open $PO --extend $PX2"
      PTAG="p${PM}_${PX}_${PO}_${PX2}"
      case $KIND in
        mix|full|pbsim|edge|affedge) GEN="\$PY $REPO/tools/affine_ref.py gen --kind $KIND --n $N --maxlen $L --seed $SEED -o \$C/pairs.tmp"
                                     CDIR=ga_${KIND}_n${N}_L${L}_s${SEED} ;;
        *) GEN="\$PY $REPO/kernels_cmp/lp_aff/gen_pairs.py --kind $KIND --n $N --maxlen $L --pe $PE --seed $SEED -o \$C/pairs.tmp"
           CDIR=ga_lp_${KIND}_n${N}_L${L}_s${SEED}_pe${PE} ;;
      esac
      ORA=true
      CMP="\$PY $REPO/tools/affine_ref.py check pairs.txt kernel.txt --maxlen $L --match $PM --mismatch $PX --open $PO --extend $PX2 --int-bits $IB"
      ;;
  *) echo "build must start with sl_ or ga_ (use scripts/run_hw.sh for gl_)"; exit 2;;
esac
RES=$REPO/results/${B}__${KIND}_n${N}_s${SEED}${RTAG:+_$RTAG}
mkdir -p $REPO/results
ssh node08 "bash -s" <<REMOTE
set -eo pipefail
source /opt/xilinx/xrt/setup.sh >/dev/null
PY=\$HOME/programs/miniconda/bin/python3
W=/scratch/\$USER/tpack/runk_\$\$; mkdir -p \$W; cd \$W
trap 'cd /; rm -rf \$W; [ -n "\${SAMPLER:-}" ] && kill \$SAMPLER 2>/dev/null; [ -n "\${PSRS:-}" ] && kill \$PSRS 2>/dev/null || true' EXIT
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
  HSTART=\$(date +%s.%N); sleep ${IDLE_PRE:-0}; HSTART=\$(date +%s.%N)
fi
( sleep 3; while true; do echo "t \$(date +%T)"; ps -eLo pid,tid,psr,pcpu,comm --sort=-pcpu | awk 'NR==1||\$4>20' | head -24 || true; sleep 10; done ) > psr.txt 2>&1 &
PSRS=\$!
{ echo "pre \$(date +%T) \$(cat /proc/loadavg)"; ps -eo user,pcpu,etime,comm --sort=-pcpu | head -6 || true;
  xbutil examine -d 0000:02:00.1 -r dynamic-regions 2>/dev/null | head -30 || true; } > load.txt
${HOST_CU_TIMES:+env HOST_CU_TIMES=1 }${HOST_PREFIX:-} $HOST --xclbin $XCL --pairs pairs.txt --out kernel.txt --nk $NK $PA --ovf-out ovf.txt $HARGS > host.json 2> host.err || { cat host.err; exit 4; }
cat host.err >&2; cp host.err $RES.cutimes.txt
{ echo "post \$(date +%T) \$(cat /proc/loadavg)"; ps -eo user,pcpu,etime,comm --sort=-pcpu | head -6 || true; } >> load.txt; cp load.txt $RES.load.txt
kill \$PSRS 2>/dev/null || true; wait \$PSRS 2>/dev/null || true; cp psr.txt $RES.psr.txt
if [ -n "\${SAMPLER:-}" ]; then kill \$SAMPLER || true; wait \$SAMPLER 2>/dev/null || true; SAMPLER=; fi
exec 9>&-   # release the card before the (slow, CPU-only) check
cp host.json $RES.host.txt; [ -s ovf.txt ] && cp ovf.txt $RES.ovf.txt; cp kernel.txt $RES.kernel.txt; [ -f power.txt ] && cp power.txt $RES.power.txt  # survive a comparator failure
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
h.update(build="$B",kind="$KIND",seed=$SEED,host_args="$PA $HARGS",xclbin="$XCL",host_bin="$HOST",host_prefix="${HOST_PREFIX:-}")
h["oracle_mismatches"]=h["mismatches"]; h["mismatches"]+=h.get("fb_verify_mismatches",0)+h.get("overlap_detect_mismatch",0)+h.get("fb_missing",0)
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
json.dump(h,open("$RES.json","w"),indent=1); print(json.dumps({k:h.get(k) for k in ("aligns_per_s_kernel","aligns_per_s_kernel_incl_fallback","aligns_per_s_overlap_measured","overlap_detect_mismatch","overflow_pairs","fallback_s","fb_verify_mismatches","sentinel_anomalies","aligns_per_s_e2e","sustain_aligns_per_s","power_w_mean","power_w_idle_loaded_median","power_w_idle_preload_median","aligns_per_joule","mismatches","pairs_checked")}))
PYEOF
rm -f $RES.host.txt $RES.power.txt
if [ "\$(\$PY -c "import json;print(json.load(open('$RES.json'))['mismatches'])")" != 0 ]; then cp compare.txt $RES.compare.txt; else rm -f $RES.kernel.txt; fi
REMOTE
