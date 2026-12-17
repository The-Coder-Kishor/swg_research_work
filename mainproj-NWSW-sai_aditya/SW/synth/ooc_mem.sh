#!/usr/bin/env bash
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH --mem=24G
#SBATCH --time=02:00:00
# usage: sbatch -J oocb -o <log> ooc_mem.sh <MEMU> <REGION> <dir>
set +u
source /home/cs2401.02/uram/rtl12/env.sh >/dev/null 2>&1
export MEMU=$1 REGION=$2
D=/home/cs2401.02/uram/rtl12/$3
rm -rf "$D"; mkdir -p "$D"; cd "$D"
cp ../sw_pe.v ../sw_chain.v ../sw_array.v ../ooc_mem.tcl .
vivado -mode batch -nojournal -log viv.log -source ooc_mem.tcl
rm -rf .Xil *.dcp
