#!/bin/bash
# Card campaign for dphls_affine_diff builds (copy of notes/reloc/hw_campaign_reloc_fast.sh): FAST_IO event-loop host,
# affine_ref check on every run. Only scorings admitted by ADiffScoringFits (|extend| <= |open|) and, for reloc r3,
# mismatch > 2*open: 2/-3/-2/-1 (default) and 3/-1/-1/-1. The minimap2 2/-4/-4/-2 is NOT admitted (not run).
# This host has no FAST_ADIFF admission check; a production host must call ADiffScoringFits.
# Usage: sbatch -c1 --mem=4G scripts/submit.sh bash notes/reloc/card_wait_then.sh bash notes/affine_diff/hw_campaign_adiff.sh <build>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
if [ $NB = 1 ]; then H=$REPO/host/bin/host_galp_ovl_idle_nb1_L2048_lt
else H=$REPO/host/bin/host_galp_ovl_idle_bm_nb${NB}_L2048_lt; [ -x $H ] || bash $REPO/scripts/build_host_kern_lp_overlap_idle_bm.sh $NB 2048 || exit 3; fi
RA=$REPO/scripts/run_hw_kern_lp3.sh; OV="--inflight 64 --pin 2"; export HOST_BIN=$H
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
step env HOST_CU_TIMES=1 $RA $B mix 10000 2 corr_fev --reps 3 $OV
step env PEN="3 -1 -1 -1" $RA $B mix 10000 2 corr_p3_m1_m1_m1 --reps 1 $OV
step env HOST_CU_TIMES=1 $RA $B affedge 1000 4 edge_fev --reps 3 $OV
step env HOST_CU_TIMES=1 $RA $B edge 0 32 edgeset_fev --reps 1 $OV
step env HOST_CU_TIMES=1 $RA $B full 20000 3 tput_fev --reps 9 $OV --idle-wait 20
step env HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RA $B full 20000 3 pwr_fev --reps 1 --duration 60 $OV --idle-wait 20
echo CAMPAIGN_DONE
