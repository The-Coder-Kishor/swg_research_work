#!/bin/bash
# Card campaign for the affine reloc + cuts builds (dphls_affine_reloc_fast): FAST_IO event-loop host
# host_galp_ovl_idle_nb<NB>_L2048_lt (built here if missing), affine_ref check on every run, same protocol as
# notes/affine_tp_fast/hw_campaign.sh plus the minimap2-like and 3/-1/-1/-1 scorings (all satisfy reloc's
# mismatch > 2*open; this host has no reloc admission check — production host must add it).
# Usage: sbatch -w node06 -c1 --mem=4G scripts/submit.sh bash notes/reloc/hw_campaign_reloc_fast.sh <build>
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1
NB=$(echo $B | sed -E 's/.*_nb([0-9]+)_.*/\1/')
H=$REPO/host/bin/host_galp_ovl_idle_bm_nb${NB}_L2048_lt  # FAST_IO block-major input
[ -x $H ] || bash $REPO/scripts/build_host_kern_lp_overlap_idle_bm.sh $NB 2048 || exit 3
RA=$REPO/scripts/run_hw_kern_lp3.sh; OV="--inflight 64 --pin 2"; export HOST_BIN=$H
step() { echo "[step $(date +%T)] $*"; "$@" || echo "[step] FAILED rc=$? : $*"; }
step env HOST_CU_TIMES=1 $RA $B mix 10000 2 corr_fev --reps 3 $OV
for P in "3 -1 -1 -1" "2 -4 -4 -2"; do T=p$(echo $P | tr ' -' '_m'); step env PEN="$P" $RA $B mix 10000 2 corr_$T --reps 1 $OV; done
step env HOST_CU_TIMES=1 $RA $B affedge 1000 4 edge_fev --reps 3 $OV
step env HOST_CU_TIMES=1 $RA $B edge 0 32 edgeset_fev --reps 1 $OV
step env HOST_CU_TIMES=1 $RA $B full 20000 3 tput_fev --reps 9 $OV --idle-wait 20
step env HOST_CU_TIMES=1 POWER=1 IDLE_PRE=20 $RA $B full 20000 3 pwr_fev --reps 1 --duration 60 $OV --idle-wait 20
echo CAMPAIGN_DONE
