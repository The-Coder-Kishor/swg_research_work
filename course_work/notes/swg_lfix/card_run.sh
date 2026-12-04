#!/bin/bash
# notes/swg_lfix/card_run.sh <build>: fixed-scoring SWG-long card campaign (self-locking), log notes/swg_lfix/card/<build>.log
# Run on node08: ssh node08 bash /home/aditya.shankar/genomic_ternary_packing_idea/notes/swg_lfix/card_run.sh <build>
cd /home/aditya.shankar/genomic_ternary_packing_idea
bash notes/reloc/card_wait_then.sh bash notes/swg_lfix/lfix_campaign.sh $1 > notes/swg_lfix/card/$1.log 2>&1
