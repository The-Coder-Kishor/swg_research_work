cd ~/fpga-client/fpga-client
X="${XCLBIN:-sw86.xclbin}"
for S in "$@"; do
  LOG=~/sw1/submit_$S.log
  ./fpga-submit $X host_ov2 --input ~/sw1/inputs/in_$S.bin --input ~/sw1/inputs/in_$S.bin.meta -- design.xclbin inputs/in_$S.bin out_$S.bin 40 > $LOG 2>&1
  R=$(grep -o "fpga-results-[0-9a-f-]*" $LOG | tail -1)
  if [ -z "$R" ] || [ "$(cat $R/meta/status 2>/dev/null)" != completed ]; then echo "STOP $S: submit failed"; tail -n 5 $LOG; exit 1; fi
  echo "== $S"; grep "^host:" $R/meta/stdout.txt
  for f in out_$S.bin out_$S.bin.ov; do echo -n "$f: "; ~/sw1/host/sw_host_tool checkbin 25 256 8 512 ~/sw1/inputs/v_$S.txt $R/out/$f | tail -n 1; done
  echo "folder $R"
  sleep 60
done
echo SETSDONE
