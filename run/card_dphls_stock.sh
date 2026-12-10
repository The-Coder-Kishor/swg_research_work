#!/bin/bash
# Card run of a STOCK DP-HLS local affine (SWG) build (course_work/dphls_stock_la, slurm/build_dphls_stock.sh) on the
# U50 in node08, from the login node. Repo-local, L=256 (no LONG_TILE) version of the course project's
# scripts/run_hw_la_ev.sh: same event-loop host (course_work/host/host_la_evloop.cpp, stock [pos][block] I/O), same
# stock oracle (course_work/tools/swg_ref.py, byte-identical to the course tools/swg_ref.py: no local stop, traceback
# to row/col 0, DP-HLS tie rules), same protocol (--mode evloop --pin 2 --inflight 64, compare --ignore-score).
#   bash run/card_dphls_stock.sh [build]          # default build la_stock_pe64_nb4_nk6_L256
# Env: SETS="kind:n:seed ..." (default: mix 10000 s2, edge s4, affedge 1000 s4, adv 2000 s7, full 200000 s3)
#      TREPS (timed reps on the full set, 11), PWR_S (sustained power phase on the full set, 30 s; 0 = skip)
#      PEN="match mismatch open extend" (2 -3 -2 -1), PMAX I12MAX TMAX (guard: 75 / 6.25 / 85).
# 1. login node: pairs + stock oracle per set (cached in results/card/<b>/run/data_<kind>_n<N>_s<seed>/, git-ignored)
# 2. node08 (run/card_dphls_stock_remote.sh): host g++, card lock, guard, host runs, park on vadd
# 3. login node: compare kernel vs oracle, write results/card/<b>/run/{corr,tput,pwr}_*.json (tput has gcups_kernel, mhz)
set -eo pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)
B=${1:-la_stock_pe64_nb4_nk6_L256}
BD=$REPO/builds/$B; XCL=$BD/$B.xclbin; BP=$BD/build_params.txt
[ -s "$XCL" ] || { echo "no xclbin $XCL"; exit 3; }
! grep -q -- "-DLONG_TILE\|-DFAST_IO" $BP || { echo "only non-LONG_TILE, non-FAST_IO stock builds"; exit 3; }
PE=$(sed -E 's/.*_pe([0-9]+)_.*/\1/' <<< $B); NB=$(sed -E 's/.*_nb([0-9]+)_.*/\1/' <<< $B)
NK=$(sed -E 's/.*_nk([0-9]+)_.*/\1/' <<< $B); L=$(sed -E 's/.*_L([0-9]+).*/\1/' <<< $B)
grep -q -- "-DPE_NUM=$PE .*-DN_BLOCKS=$NB " $BP && grep -q "NK=$NK " $BP || { echo "name/params disagree: $(cat $BP)"; exit 3; }
SETS=${SETS:-"mix:10000:2 edge:0:4 affedge:1000:4 adv:2000:7 full:200000:3"}
PEN=${PEN:-"2 -3 -2 -1"}; read -r PM PX PO PG <<< "$PEN"
# no LONG_TILE: type_t = ap_fixed<16,12> -> 12 integer bits, NINF -1024 (course_work/dphls_stock_la/kernels/local_affine/params.h)
IB=12
R=$REPO/results/card/$B; W=$R/run; mkdir -p $W
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 NUMBA_NUM_THREADS=1  # login node: RLIMIT_NPROC 200
PY=${PY:-python3}; ORC=$REPO/course_work/tools/swg_ref.py
echo "[stock] $(date -Is) $B PE=$PE NB=$NB NK=$NK L=$L pen=$PEN sets=$SETS" | tee -a $R/card.log
for s in $SETS; do IFS=: read -r K N S <<< "$s"; D=$W/data_${K}_n${N}_s${S}; mkdir -p $D
  [ -s $D/pairs.txt ] || $PY $ORC gen --kind $K --n $N --maxlen $L --seed $S -o $D/pairs.txt
  [ -s $D/oracle.txt ] || $PY $ORC oracle $D/pairs.txt -o $D/oracle.txt --pe $PE --maxlen $L --match $PM --mismatch $PX \
      --open $PO --extend $PG --int-bits $IB > $D/oracle_stats.txt
  echo "[stock] set $K n$N s$S: $(wc -l < $D/pairs.txt) pairs; $(cat $D/oracle_stats.txt)" | tee -a $R/card.log
done
cp $BD/$B.xclbin.info $BD/build_params.txt $R/ 2>/dev/null || true
ssh -o BatchMode=yes node08 "bash -ic 'u50 >/dev/null 2>&1; env PMAX=${PMAX:-75} I12MAX=${I12MAX:-6.25} TMAX=${TMAX:-85} \
  TREPS=${TREPS:-11} PWR_S=${PWR_S:-30} bash $REPO/run/card_dphls_stock_remote.sh $R $XCL $NB $NK $L \"$SETS\" \"$PM $PX $PO $PG\"'" 2>&1 \
  | grep -vE "cannot set terminal process group|no job control" | tee -a $R/card.log
grep -q "^\[stock\] REMOTE_DONE" $R/card.log || { echo "[stock] remote run failed, see $R/card.log"; exit 4; }
# compare + JSON (login node)
for s in $SETS; do IFS=: read -r K N S <<< "$s"; D=$W/data_${K}_n${N}_s${S}; T=${K}_n${N}_s${S}
  [ -s $W/$T.kernel.txt ] || { echo "[stock] missing $W/$T.kernel.txt"; continue; }
  $PY $ORC compare $D/oracle.txt $W/$T.kernel.txt --ignore-score > $W/$T.compare || true
  echo "[stock] compare $T: $(head -1 $W/$T.compare)" | tee -a $R/card.log
done
$PY - "$R" "$B" "$PE" "$SETS" "$PM $PX $PO $PG" <<'PYEOF' | tee -a $R/card.log
import json, os, re, sys, glob
R, B, PE, SETS, PEN = sys.argv[1:]; W = os.path.join(R, "run")
info = open(os.path.join(R, B + ".xclbin.info")).read() if os.path.exists(os.path.join(R, B + ".xclbin.info")) else ""
m = re.search(r"Name:\s+DATA_CLK\s+Index:\s+\d+\s+Type:\s+DATA\s+Frequency:\s+(\d+) MHz", info)
a = re.search(r"ulp_ucs_aclk_kernel_00.*?Achieved Freq:\s+([\d.]+) MHz", info, re.S)
mhz = float(m.group(1)) if m else None; mhz_ach = float(a.group(1)) if a else None
pw = []
gp = os.path.join(R, "power_guard.csv")
if os.path.exists(gp):
    for l in open(gp).read().splitlines()[1:]:
        f = l.split()
        try: pw.append((float(f[0]), float(f[1]), float(f[2]), float(f[3])))
        except (ValueError, IndexError): pass
def win(t0, t1):
    v = sorted(p for t, p, i, c in pw if t0 <= t <= t1)
    return dict(power_samples=len(v), power_w_median=v[len(v)//2], power_w_mean=sum(v)/len(v), power_w_max=v[-1]) if v else {}
for s in SETS.split():
    K, N, S = s.split(":"); T = f"{K}_n{N}_s{S}"
    for tag in ("corr", "tput", "pwr"):
        hj = os.path.join(W, f"host_{tag}_{T}.json")  # raw host output (not tput*.json: paper_figs globs that)
        if not os.path.exists(hj): continue
        h = json.load(open(hj))
        c = open(os.path.join(W, T + ".compare")).read() if os.path.exists(os.path.join(W, T + ".compare")) else ""
        mm = re.search(r"pairs=(\d+) other_lines=(\d+) mismatches=(\d+)", c)
        h.update(pairs_checked=int(mm.group(1)) if mm else 0, mismatches=int(mm.group(3)) if mm else -1,
                 oracle=f"course_work/tools/swg_ref.py --pe {PE} --int-bits 12 (stock; score ignored)",
                 compare_note="kernel output of the warm-up pass of the corr (full: tput) run of this set; pwr run output cmp-checked against it on node08",
                 build=B, kind=K, n=int(N), seed=int(S), penalties=[int(x) for x in PEN.split()],
                 mhz=mhz, mhz_achieved_link=mhz_ach, clock_source="xclbin DATA_CLK (auto-scaled)")
        ep = os.path.join(W, f"{tag}_{T}.epoch")
        if os.path.exists(ep):
            t0, t1 = map(float, open(ep).read().split()[:2]); h.update(run_start_epoch=t0, run_end_epoch=t1)
            if "sustain_start_epoch" in h: h.update(win(h["sustain_start_epoch"] + 2, h["sustain_end_epoch"]))
            else: h.update(win(t0, t1))
        if K == "full" and tag == "tput":
            h["gcups_arith"] = (f"{h['aligns_per_s_kernel']:.1f} aln/s x 65,536 cells / 1e9 = "
                                f"{h['aligns_per_s_kernel'] * 65536 / 1e9:.3f} GCUPS")
        json.dump(h, open(os.path.join(W, f"{tag}_{T}.json"), "w"), indent=1)
        print(f"[stock] {tag}_{T}: " + json.dumps({k: h.get(k) for k in ("aligns_per_s_kernel", "gcups_kernel", "aligns_per_s_e2e",
              "sustain_aligns_per_s", "power_w_median", "power_w_max", "mismatches", "pairs_checked", "mhz")}))
PYEOF
echo "[stock] DONE $(date -Is)" | tee -a $R/card.log
