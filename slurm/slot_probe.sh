#!/bin/bash
# PLAN_2TCUPS M1 probe: csim cycle model (SHORT_CYCLES rounds) and exactness with NSLOT pointer-store slots per stream.
# Usage: PRESET=v4_qr NSLOTS="4 2" sbatch slurm/slot_probe.sh   -> out/slot_probe/<design>/summary.txt
#SBATCH -J swg_slot
#SBATCH --cpus-per-task=8
#SBATCH --mem=32G
#SBATCH --time=04:00:00
#SBATCH --exclude=node01,node04,node05,node08
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
OUT=$REPO/out/slot_probe/$DESIGN${PROBE_TAG:+_$PROBE_TAG}; mkdir -p $OUT; DATA=$REPO/out/data; d=$REPO/designs/$DESIGN
FX="-DSWG_FIXED_SC -DSWG_FM=2 -DSWG_FX=-3 -DSWG_FO=-2 -DSWG_FE=-1"
run() {  # <nslot> <kind> <n> <seed> <kbm> [env]
  local ns=$1 kind=$2 n=$3 seed=$4 kbm=$5 envs=${6:-X=1}; local tag=ns${ns}_${kind}_n${n}_kb${kbm}_${envs//[^A-Za-z0-9]/_}; local w=$OUT/$tag; mkdir -p $w
  local ds=$DATA/${kind}_n${n}_L256_s${seed}_pe256_2_m3_m2_m1
  ( flock 8; [ -s $ds/pairs.txt ] || { mkdir -p $ds; $PY tools/swg_ref.py gen --kind $kind --n $n --maxlen 256 --seed $seed -o $ds/pairs.txt; }
    [ -s $ds/oracle.txt ] || $PY tools/swg_ref.py oracle $ds/pairs.txt -o $ds/oracle.txt --pe 256 --maxlen 256 --int-bits 12 --match 2 --mismatch -3 --open -2 --extend -1 > $ds/stats.txt ) 8>$DATA/.probe_lock
  g++ -O2 -std=c++14 -w -DMAX_QUERY_LENGTH=256 -DMAX_REFERENCE_LENGTH=256 -DPE_NUM=256 -DN_BLOCKS=1 -DVPP_CLI -DFAST_IO -DFAST_KB \
    -DFAST_KB_MAX=$kbm -DFAST_TBOUT=3 $FX -DNSLOT=$ns ${PROBE_DEFS:-} -I$d/kernels/local_affine -I$d/include -I$XHLS_INC \
    $d/tb/tb_local_affine.cpp $d/src/short_top.cpp -o $w/tb > $w/build.log 2>&1 || { echo "$tag BUILD_FAIL"; return; }
  env $envs SHORT_CYCLES=1 $w/tb $ds/pairs.txt $w/kernel.txt 2 -3 -2 -1 > $w/tb.log 2>&1 || true
  local fl=$(grep -c -E "LEFTOVER|STORE_LATE|HANG|SWGS_DROP" $w/tb.log || true)
  local cmp=$($PY tools/swg_ref.py compare $ds/oracle.txt $w/kernel.txt --ignore-score 2>&1 | tail -1)
  local r=$(grep -oE "rounds=[0-9]+" $w/tb.log | awk -F= '{s+=$2} END{print s}')
  echo "$tag rounds=$r flags=$fl $cmp"; rm -f $w/tb
}
export -f run; export OUT DATA d PY XHLS_INC FX PROBE_DEFS
for ns in ${NSLOTS:-4 2}; do for k in "full 2000 3 64" "adv 2000 7 64" "mix 2000 5 64"; do echo "$ns $k"; echo "$ns $k X=1 SHORT_SLOWWALK=1" | sed 's/ X=1 / /'; done; done \
  | xargs -P ${SLURM_CPUS_PER_TASK:-8} -L 1 bash -c 'run "$0" "$@"' | sort | tee $OUT/summary.txt
echo SLOT_PROBE_DONE
