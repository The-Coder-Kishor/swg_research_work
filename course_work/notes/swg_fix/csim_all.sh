#!/bin/bash
# notes/swg_fix/csim_all.sh (2026-11-30): csim gate of dphls_swg_fix (fixed-scoring SWG-short from the SWG research
# archive's swg_v4_nh). Copy of notes/swg_short3/csim_all.sh (runs notes/swg_short3/csim_swgs.sh with TREE=dphls_swg_fix)
# plus a verdict. Usage (sbatch -x node08): bash notes/swg_fix/csim_all.sh   (LIST, P env as before)
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; R=$REPO/notes/swg_fix; export TREE=dphls_swg_fix
run() { sub=$1; envs=$2; sc=$3; shift 3
  case $sc in d) S="2 -3 -2 -1";; e) S="2 -3 -2 -2";; b) S="1 -4 -6 -1";; p) S="3 -1 -1 -1";; esac
  mkdir -p $R/csimk/$sub; env $(echo $envs | tr , " ") SC="$S" OUTROOT=$R/csimk/$sub SHORT_CYCLES=1 timeout 1800 $REPO/notes/swg_short3/csim_swgs.sh "$@" > $R/csimk/$sub/_out_$(echo "$sc $*" | tr -c 'A-Za-z0-9' '_').txt 2>&1 || echo "rc=$? (timeout 124)" >> $R/csimk/$sub/_out_$(echo "$sc $*" | tr -c 'A-Za-z0-9' '_').txt; }
export -f run; export R REPO
grep -v '^#' ${LIST:-$R/csim_list.txt} | grep . | xargs -P ${P:-8} -L 1 bash -c 'run $0 "$@"'
# verdict: base = mismatches=0, flags=0, pairs = N, no SWG_RANGE / SWGS_REFUSED / timeout; mutants must mismatch
fail=0; n=0
for f in $R/csimk/*/swgs_*/compare.txt; do n=$((n+1)); d=$(dirname $f); t=$(basename $d); sub=$(basename $(dirname $d))
  m=$(grep -oE "mismatches=[0-9]+" $f | head -1 | cut -d= -f2); fl=$(grep -oE "^flags=[0-9]+" $f | cut -d= -f2)
  np=$(grep -oE "^pairs=[0-9]+" $f | head -1 | cut -d= -f2); want=$(echo $t | sed -E 's/.*_n([0-9]+)_s.*/\1/')
  bad=$(grep -cE "SWG_RANGE|SWGS_REFUSED" $d/tb.log 2>/dev/null)
  if [[ $sub == *mut* ]]; then
    [ "${m:-0}" != 0 ] && r="PASS(caught m=$m)" || { r="FAIL(mutant not caught)"; fail=1; }
  else
    if [ "$m" = 0 ] && [ "${fl:-0}" = 0 ] && [ "$np" = "$want" ] && [ "${bad:-0}" = 0 ]; then r=PASS; else r="FAIL(m=$m flags=$fl pairs=$np/$want range/refused=$bad)"; fail=1; fi
  fi
  echo "$r $sub/$t"
done
TO=$(grep -l "^rc=" $R/csimk/*/_out_*.txt 2>/dev/null); [ -n "$TO" ] && { echo "FAIL(timeout or rc): $TO"; fail=1; }
NL=$(grep -v '^#' ${LIST:-$R/csim_list.txt} | grep -c .)
[ "$n" = "$NL" ] || { echo "FAIL: $n compare files for $NL list lines"; fail=1; }
[ $fail = 0 ] && echo "CSIM_PASS dphls_swg_fix ($n runs)" || { echo "CSIM_FAIL dphls_swg_fix"; exit 1; }
