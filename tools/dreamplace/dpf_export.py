#!/usr/bin/env python3
"""Map a DREAMPlaceFPGA solution (<result>/design/design.final.pl) back to device site names.

DREAMPlaceFPGA's own writeTcl() aborts on the OOC design's BUFGCE cells (fixed nodes parked at (0,0,0), which
have no site), so this re-reads the database from the same JSON, loads the .pl and writes
  <out_dir>/dpf_sites.txt  : cell  site  [bel]   for every movable node (LUT/FF rows carry DREAMPlaceFPGA's BEL guess)
  <out_dir>/dpf_loc.tcl    : Tcl dict of RAMB/DSP sites for pr_cu.tcl
plus a short spread summary (clock regions / SLR of the hard blocks).
Usage (DREAMPlaceFPGA root as cwd, dpf_env python): dpf_export.py <json> <final.pl> <out_dir>
"""
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.join(os.getcwd(), "dreamplacefpga"))
sys.path.insert(0, os.getcwd())
import logging  # noqa: E402

logging.basicConfig(level=logging.WARNING)
from Params import ParamsFPGA  # noqa: E402
from PlaceDB import PlaceDBFPGA  # noqa: E402

js, pl, out = sys.argv[1:4]
os.makedirs(out, exist_ok=True)
params = ParamsFPGA()
params.load(js)
db = PlaceDBFPGA()
db(params)
for line in open(pl):  # final.pl rows are "name x y z" (PlaceDB.read_pl expects 5 fields)
    t = line.split()
    if len(t) >= 4 and t[0] in db.node_name2id_map:
        i = db.node_name2id_map[t[0]]
        db.node_x[i], db.node_y[i], db.node_z[i] = float(t[1]), float(t[2]), int(t[3])
names, types = db.node_names, db.node_types
fence = db.node2fence_region_map
miss = Counter()
hard = []
with open(os.path.join(out, "dpf_sites.txt"), "w") as f:
    for i in range(db.num_physical_nodes):
        key = (int(db.node_x[i]), int(db.node_y[i]), int(db.node_z[i]))
        site = db.loc2site_map.get(key)
        if site is None:
            miss[str(types[i])] += 1
            continue
        if fence[i] < 2:
            f.write("%s %s %s\n" % (names[i], site, db.map_bel(db.node_z[i], types[i])))
        else:
            f.write("%s %s\n" % (names[i], site))
            hard.append((str(names[i]), site))
with open(os.path.join(out, "dpf_loc.tcl"), "w") as f:
    f.write("set dpf_loc {\n")
    for c, s in hard:
        f.write("  {%s} %s\n" % (c, s))
    f.write("}\n")
ys = Counter()
for _, s in hard:
    y = int(s.split("Y")[-1])
    # xcu50: SLR0 = RAMB36 Y0-47 / DSP Y0-95 (240 CLB rows per SLR, 5 rows per RAMB36, 2.5 per DSP)
    slr = (y // 48) if s.startswith("RAMB") else (y // 96)
    ys["SLR%d" % slr] += 1
print("hard blocks", len(hard), dict(Counter(s.split("_")[0] for _, s in hard)), "by SLR", dict(ys))
print("nodes without a site (skipped):", dict(miss))
