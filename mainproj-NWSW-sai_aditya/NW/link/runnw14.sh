cd ~/uram/card5
X=nw350_a134
for R in 1 4; do
  cp $X.xclbin design.xclbin
  ./fpga-submit design.xclbin host_ov5 --input in_nw_x4.bin --input in_nw_x4.bin.meta -- design.xclbin inputs/in_nw_x4.bin out_${X}_R$R.bin 40 3 $R > lognw14_${X}_R$R.txt 2>&1
  D=$(grep -o "fpga-results-[0-9a-f-]*" lognw14_${X}_R$R.txt | tail -n 1)
  echo "== $X R=$R $(cat $D/meta/status) $D"; grep "^host:" $D/meta/stdout.txt
done
echo RUNNW14DONE
