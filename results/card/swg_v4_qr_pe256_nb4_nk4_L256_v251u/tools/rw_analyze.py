#!/usr/bin/env python3
"""RapidWright placement / routing analysis of a routed DCP (OOC CU or full chip).

Usage: rw_analyze.py <routed.dcp> <out_dir> [group_regex ...]
Writes <out_dir>/rw_report.txt (per-group placement boxes, clock regions, SLRs; top fanout and longest nets) and
<out_dir>/rw_pblocks.tcl (one draft pblock per group = the clock regions holding >= 90 % of its cells).
Groups default to the engine processes (FillTask / WalkTask / words FIFO per engine) plus the rest of each CU.
Read-only: the DCP is never modified.
"""
import re
import sys
from collections import Counter, defaultdict

import rapidwright  # noqa: F401  (starts the JVM)
from com.xilinx.rapidwright.design import Design

dcp, out = sys.argv[1], sys.argv[2]
pats = sys.argv[3:] or [
    r"(.*?seq_align_multiple_static_\d+)?.*?KPN_U0/(FillTask_\d+)_U0",
    r"(.*?seq_align_multiple_static_\d+)?.*?KPN_U0/(WalkTask_\d+_\d+)_U0",
    r"(.*?seq_align_multiple_static_\d+)?.*?KPN_U0/(words_\d+_\d+)_U",
    r"(.*?seq_align_multiple_static_\d+)()",
]
rx = [re.compile(p) for p in pats]

d = Design.readCheckpoint(dcp)
print("device", d.getDevice().getName(), "cells", d.getCells().size(), "nets", d.getNets().size(), flush=True)


def group_of(name):
    for r in rx:
        m = r.match(name)
        if m:
            cu = (m.group(1) or "").split("/")[-1]
            g = m.group(2) if m.lastindex and m.lastindex >= 2 else ""
            return (cu + "/" + g).strip("/") or "top"
    return None


boxes = defaultdict(lambda: [10**9, 10**9, -1, -1, 0])
crs = defaultdict(Counter)
slrs = defaultdict(Counter)
for c in d.getCells():
    s = c.getSite()
    if s is None:
        continue
    g = group_of(str(c.getName()))
    if g is None:
        continue
    t = s.getTile()
    x, y = t.getColumn(), t.getRow()
    b = boxes[g]
    b[0], b[1], b[2], b[3], b[4] = min(b[0], x), min(b[1], y), max(b[2], x), max(b[3], y), b[4] + 1
    cr = t.getClockRegion()
    crs[g][str(cr.getName()) if cr else "?"] += 1
    slr = t.getSLR()
    slrs[g][slr.getId() if slr else -1] += 1

fan, plen = [], []
for n in d.getNets():
    if n.isClockNet() or n.isStaticNet():
        continue
    k = n.getPins().size() - 1
    src = n.getSource()
    sn = str(src.getSiteInst().getName()) if src is not None and src.getSiteInst() is not None else "?"
    fan.append((k, str(n.getName()), sn))
    plen.append((n.getPIPs().size(), str(n.getName()), k))
fan.sort(reverse=True)
plen.sort(reverse=True)

with open(out + "/rw_report.txt", "w") as f:
    f.write(f"dcp {dcp}\n\n== placement per group (tile col/row box, cells, clock regions >= 2 %, SLRs)\n")
    for g in sorted(boxes):
        x0, y0, x1, y1, n = boxes[g]
        tot = sum(crs[g].values())
        top = ", ".join(f"{k}:{v * 100 // tot}%" for k, v in crs[g].most_common() if v * 50 >= tot)
        f.write(f"{g:40s} cells {n:7d}  box x{x0}-{x1} y{y0}-{y1} ({x1 - x0 + 1}x{y1 - y0 + 1})  "
                f"SLR {dict(slrs[g])}  CR {top}\n")
    f.write("\n== top 30 nets by fanout (fanout, net, source site)\n")
    for k, nm, sn in fan[:30]:
        f.write(f"{k:6d}  {nm}  @{sn}\n")
    f.write("\n== top 30 nets by routed PIPs (pips, net, fanout)\n")
    for p, nm, k in plen[:30]:
        f.write(f"{p:6d}  {nm}  fanout {k}\n")

with open(out + "/rw_pblocks.tcl", "w") as f:
    f.write("# Draft pblocks from rw_analyze.py: clock regions holding >= 90 % of each group's placed cells.\n")
    for g in sorted(crs):
        tot, acc, keep = sum(crs[g].values()), 0, []
        for k, v in crs[g].most_common():
            keep.append(k)
            acc += v
            if acc * 10 >= tot * 9:
                break
        pb = "pb_" + re.sub(r"\W", "_", g)
        f.write(f"create_pblock {pb}\nresize_pblock {pb} -add {{{' '.join('CLOCKREGION_' + k for k in keep)}}}\n")
        f.write(f"# add_cells_to_pblock {pb} [get_cells -hier <{g}>]\n")
print("RW_DONE", out + "/rw_report.txt", flush=True)
