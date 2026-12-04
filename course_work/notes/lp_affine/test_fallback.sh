#!/bin/bash
# Offline validation of the C++ CPU fallback (host/affine_fallback.h) used by host/host_kern_lp.cpp.
# Run inside sbatch:  sbatch --cpus-per-task=16 scripts/submit.sh notes/lp_affine/test_fallback.sh
# (1) oracle: for every set, the fallback output (all pairs recomputed) must pass tools/affine_ref.py check with
#     exact_match == compared and mismatches == 0 (exact is the tie-rule-sensitive test; optimal alone is not);
# (2) kernel: for adv / edge / mix at the hardware scoring, the fallback output must be byte-identical to the unmodified
#     r3 kernel's C-sim output (dphls_affine TB_SCHEME=2, csim_lp.sh KEEP=1), including the stream-cap (full=1) lines.
set -o pipefail
ulimit -s unlimited 2>/dev/null || true
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
PY=$HOME/programs/miniconda/bin/python3
W=/scratch/$USER/tpack/lpfb_test_$$; mkdir -p $W
OUT=$REPO/results/lp_affine/fallback_test.log
T=${SLURM_CPUS_PER_TASK:-8}
g++ -O2 -std=c++17 -pthread -I$REPO/host $REPO/host/test_affine_fallback.cpp -o $W/fb || exit 1
FAIL=0
run() {  # kind n seed L "m x o e" ib
  local K=$1 N=$2 S=$3 L=$4 PEN=$5 IB=$6; read -r PM PX PO PE <<< "$PEN"
  local P=$W/pairs_${K}_${N}_${S}_${L}.txt
  [ -s $P ] || $PY $REPO/kernels_cmp/lp_aff/gen_pairs.py --kind $K --n $N --maxlen $L --pe 128 --seed $S -o $P
  local O=$W/fb_${K}_${S}_${L}_$(echo $PEN | tr ' -' '_m')_$IB.txt
  local st; st=$($W/fb $P $O $L $PM $PX $PO $PE $IB $T)
  local c; c=$($PY $REPO/tools/affine_ref.py check $P $O --maxlen $L --match $PM --mismatch $PX --open $PO --extend $PE --int-bits $IB | head -1)
  local ok=PASS
  echo "$c" | grep -q " mismatches=0 " || ok=FAIL
  local cmp=$(echo "$c" | sed -E 's/.*compared=([0-9]+).*/\1/') ex=$(echo "$c" | sed -E 's/.*exact_match=([0-9]+).*/\1/')
  [ "$cmp" = "$ex" ] || ok=FAIL
  [ $ok = PASS ] || FAIL=1
  echo "[$ok] oracle kind=$K n=$N seed=$S L=$L pen=$PEN ib=$IB | $c | $st"
}
{
echo "== fallback test $(date -Is) host=$(hostname) threads=$T"
for PEN in "2 -3 -2 -1" "3 -1 -1 -1" "2 -4 -4 -2"; do
  run mix 400 57 2048 "$PEN" 16
  run edge 0 32 2048 "$PEN" 16
  run affedge 60 34 2048 "$PEN" 16
  run adv 0 33 2048 "$PEN" 16
  run repeat 100 35 2048 "$PEN" 16
  run shortlast 60 38 2048 "$PEN" 16
  run full 40 3 2048 "$PEN" 16
  run mix 1000 13 256 "$PEN" 14      # non-LONG_TILE range: 14-bit wrap exercised harder
done
run e10 40 31 2048 "2 -3 -2 -1" 16
AFF_FB_GENERIC=1 run mix 400 57 2048 "2 -3 -2 -1" 16   # generic int64-modulo path (fast int16 path is the default at ib=16)
echo "    (above line: AFF_FB_GENERIC=1)"
run pbsim30 40 31 2048 "2 -3 -2 -1" 16
# (2) byte-identity with the r3 kernel's C-sim output (hardware defines, hardware scoring)
for K in adv edge mix; do
  case $K in adv) N=0; S=33;; edge) N=0; S=32;; mix) N=120; S=57;; esac
  P=$W/pairs_${K}_${N}_${S}_2048.txt
  [ -s $P ] || $PY $REPO/kernels_cmp/lp_aff/gen_pairs.py --kind $K --n $N --maxlen 2048 --pe 128 --seed $S -o $P
  CS=/scratch/$USER/tpack/lpfb_csim_$$
  KEEP=1 CSIM_DIR=$CS TAG=$K PAIRS=$P KIND=$K COMMON="-DLONG_TILE -DTB_IMPL=2" LPDEFS="-DLP_ZLINES=16384" \
    $REPO/kernels_cmp/lp_aff/csim_lp.sh 128 1 2048 $N $S > $W/csim_$K.log 2>&1
  tail -n +1 $W/csim_$K.log | grep -E "pairs=|RESULT" | sed 's/^/    csim: /'
  $W/fb $P $W/fbk_$K.txt 2048 2 -3 -2 -1 16 $T > /dev/null
  R=$($PY $REPO/tools/affine_ref.py same $CS/$K/s2.out $W/fbk_$K.txt); rc=$?
  ovf=$(grep -c " -1 -1 " $CS/$K/lp.out || true)
  [ $rc = 0 ] && ok=PASS || { ok=FAIL; FAIL=1; }
  echo "[$ok] kernel-identity kind=$K (r3 csim s2.out vs C++ fallback, all pairs) $R; LP Z16k flagged in this set: $ovf"
  rm -rf $CS
done
echo "OVERALL $([ $FAIL = 0 ] && echo PASS || echo FAIL)"
} 2>&1 | tee $OUT
rm -rf $W
grep -q "OVERALL PASS" $OUT
