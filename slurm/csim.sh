#!/bin/bash
# C simulation of the selected design vs tools/swg_ref.py, over csim/list_<design>.txt (exactness, stalls, 5 scorings,
# mutants that must FAIL). Usage: PRESET=<p> sbatch slurm/csim.sh   (or run directly on any node with g++ + numba)
#SBATCH -J swg_csim
#SBATCH --cpus-per-task=16
#SBATCH --mem=64G
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
OUT=$REPO/out/csim/$DESIGN; mkdir -p $OUT; DATA=$REPO/out/data
LIST=${LIST:-$REPO/csim/list_$DESIGN.txt}

one() {  # <subdir> <env,env> <sc> <PE> <NB> <L> <N> <seed> <kind> <kbmax> [extra -D...]
  local sub=$1 envs=$2 sc=$3 pe=$4 nb=$5 l=$6 n=$7 seed=$8 kind=$9 kbm=${10}; shift 10; local x="$*"
  case $sc in d) S="2 -3 -2 -1";; e) S="2 -3 -2 -2";; p) S="3 -1 -1 -1";; q) S="1 -4 -2 -2";; u) S="1 -1 -1 -1";; esac
  read SM SX SO SE <<< "$S"
  local tag=${sub}_pe${pe}_nb${nb}_${kind}_n${n}_s${seed}_kb${kbm}_${sc}$(echo "$x" | tr -c 'A-Za-z0-9' '_')
  local w=$OUT/$tag; mkdir -p $w
  local ds=$DATA/${kind}_n${n}_L${l}_s${seed}_pe${pe}_$(echo $S | tr ' -' '_m')
  local d=$REPO/designs/$DESIGN
  g++ -O2 -std=c++14 -w -DMAX_QUERY_LENGTH=$l -DMAX_REFERENCE_LENGTH=$l -DPE_NUM=$pe -DN_BLOCKS=$nb -DVPP_CLI \
    -DFAST_IO -DFAST_KB -DFAST_KB_MAX=$kbm -DFAST_TBOUT=3 $x -I$d/kernels/local_affine -I$d/include -I$XHLS_INC \
    $d/tb/tb_local_affine.cpp $d/src/short_top.cpp -o $w/tb > $w/build.log 2>&1 || { echo "tag=$tag BUILD_FAIL" > $w/compare.txt; return; }
  mkdir -p $ds
  ( flock 8
    [ -s $ds/pairs.txt ]  || $PY $REPO/tools/swg_ref.py gen --kind $kind --n $n --maxlen $l --seed $seed -o $ds/pairs.txt
    [ -s $ds/oracle.txt ] || $PY $REPO/tools/swg_ref.py oracle $ds/pairs.txt -o $ds/oracle.txt --pe $pe --maxlen $l \
        --int-bits 12 --match $SM --mismatch $SX --open $SO --extend $SE > $ds/stats.txt
  ) 8>$ds/.lock
  env $(echo $envs | tr , ' ') SHORT_CYCLES=1 $w/tb $ds/pairs.txt $w/kernel.txt $SM $SX $SO $SE > $w/tb.log 2>&1 || true
  { echo "tag=$tag"; grep -c -E "LEFTOVER|STORE_LATE|HANG|SWGS_DROP" $w/tb.log | sed 's/^/flags=/'
    $PY $REPO/tools/swg_ref.py compare $ds/oracle.txt $w/kernel.txt --ignore-score; } > $w/compare.txt 2>&1 || true
  rm -f $w/tb
}
export -f one; export OUT DATA DESIGN REPO PY XHLS_INC
grep -v '^#' $LIST | grep . | xargs -P ${SLURM_CPUS_PER_TASK:-8} -L 1 bash -c 'one "$0" "$@"' || true  # the verdict below decides

# verdict: base runs must be exact with no flags; *mut* runs must be caught (mismatches > 0 or drop flag)
fail=0
for f in $OUT/*/compare.txt; do t=$(head -1 $f); m=$(grep -oE "mismatches=[0-9]+" $f | cut -d= -f2); fl=$(grep -oE "^flags=[0-9]+" $f | cut -d= -f2)
  if grep -q BUILD_FAIL $f; then echo "FAIL build  $t"; fail=1
  elif [[ $t == *mut* ]]; then [ "${m:-0}" != 0 ] || [ "${fl:-0}" != 0 ] || { echo "FAIL mutant not caught  $t"; fail=1; }
  else [ "${m:-x}" = 0 ] && [ "${fl:-0}" = 0 ] || { echo "FAIL $t mismatches=$m flags=$fl"; fail=1; }; fi
done
[ $fail = 0 ] && echo "CSIM_PASS $DESIGN ($(ls -d $OUT/*/ | wc -l) runs)" || { echo "CSIM_FAIL $DESIGN"; exit 1; }
