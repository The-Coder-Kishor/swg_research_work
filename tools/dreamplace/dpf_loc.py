#!/usr/bin/env python3
"""Turn DREAMPlaceFPGA's place_cells.tcl (write_tcl_flag) into a Tcl dict of RAMB/DSP sites for pr_cu.tcl.
Usage: dpf_loc.py <place_cells.tcl> <out loc.tcl>"""
import re
import sys

src, dst = sys.argv[1:3]
pairs = []
for line in open(src):
    m = re.match(r"\s*(\S+)\s+((RAMB36|DSP48E2)_X\d+Y\d+)\s*\\?$", line)
    if m:
        pairs.append((m.group(1), m.group(2)))
with open(dst, "w") as f:
    f.write("set dpf_loc {\n")
    for c, s in pairs:
        f.write("  {%s} %s\n" % (c, s))
    f.write("}\n")
print(len(pairs), "hard-block sites,", sum(s.startswith("RAMB") for _, s in pairs), "RAMB,",
      sum(s.startswith("DSP") for _, s in pairs), "DSP")
