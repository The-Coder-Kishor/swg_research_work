#!/bin/bash
# Finish build.sh's post-link steps for a build whose v++ link completed but whose wrapper exited (file ops only).
set -eo pipefail
REPO=$1; BUILD_NAME=$2; W=$3; DESIGN=$4
OUT=$REPO/builds/$BUILD_NAME; cd $W
grep -q "Created $BUILD_NAME.xclbin" vpp_link.log
cp $BUILD_NAME.xclbin vpp_link.log $OUT/; cp *.xclbin.info $OUT/ 2>/dev/null || true
rsync -a _x/reports/ $OUT/reports/ || true
grep -iE "kernel.*freq|Achieved" vpp_link.log | tail -3 > $OUT/freq.txt || true
B=$REPO/dist/$BUILD_NAME; rm -rf $B; mkdir -p $B/include $B/tools
cp $OUT/$BUILD_NAME.xclbin $B/; cp $REPO/host/host_la_evloop_short.cpp $B/; cp -r $REPO/designs/$DESIGN/include/. $B/include/
cp $REPO/designs/$DESIGN/kernels/local_affine/*.h $B/include/; cp $REPO/tools/*.py $B/tools/; cp $REPO/run/run_perf.sh $B/
echo "DESIGN=$DESIGN NB=4 NK=4 PE=256 L=256 FIXED_SC=\"2 -3 -2 -1\"" > $B/bundle.env
echo "salvaged" >> $OUT/build_params.txt
tar -C $REPO/dist -czf $REPO/dist/$BUILD_NAME.tar.gz $BUILD_NAME
echo "SALVAGE_DONE $REPO/dist/$BUILD_NAME.tar.gz"
