#!/bin/bash
# notes/swg_chase/card_run.sh <build>: card campaign for an SWG chase build, log to notes/swg_chase/card/<build>.log
cd /home/aditya.shankar/genomic_ternary_packing_idea
bash notes/reloc/card_wait_then.sh bash notes/swg_fast/hw_campaign_swgf.sh $1 > notes/swg_chase/card/$1.log 2>&1
