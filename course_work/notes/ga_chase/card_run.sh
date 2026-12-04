#!/bin/bash
# notes/ga_chase/card_run.sh <build>: global-affine card campaign (the current best's script), logged per build.
R=/home/aditya.shankar/genomic_ternary_packing_idea; cd $R; mkdir -p notes/ga_chase/card
bash notes/affine_lean/hw_campaign_gal.sh $1 > notes/ga_chase/card/$1.log 2>&1
