#!/usr/bin/env python3
# Summarise out/power_sweep/<build>/<MHz>.{csv,json,rc} (same windows as tools/power_sweep.sh) and fit load power
# P = a + b*MHz.  Usage: python3 tools/power_sweep_summary.py out/power_sweep/<build>
import glob, json, os, sys
o = sys.argv[1]; pts = []
for c in sorted(glob.glob(f"{o}/*.csv"), key=lambda p: int(os.path.basename(p)[:-4])):
    f = os.path.basename(c)[:-4]
    rows = [l.split() for l in open(c) if l[0].isdigit()]
    rows = [tuple(map(float, r)) for r in rows if len(r) == 5]
    try: h = json.load(open(f"{o}/{f}.json"))
    except Exception: h = {}
    win = lambda a, b: [r for r in rows if a <= r[0] <= b]
    idle = win(h.get("idle_start_epoch", 0) + 0.5, h.get("idle_end_epoch", 0))
    load = win(h.get("sustain_start_epoch", 0) + 0.5, h.get("sustain_end_epoch", 0))
    if not load: print(f"{f} MHz: no load window"); continue
    m = lambda v, i: (sum(x[i] for x in v) / len(v), max(x[i] for x in v))
    pi, pl, il, tl = m(idle, 1) if idle else (0, 0), m(load, 1), m(load, 2), m(load, 3)
    print(f"{f} MHz: idle {pi[0]:.1f} W | load mean {pl[0]:.1f} W peak {pl[1]:.1f} W, 12V mean {il[0]:.2f} A peak {il[1]:.2f} A, FPGA peak {tl[1]:.0f} C")
    pts.append((int(f), pl[0], pl[1], il[1]))
if len(pts) >= 2:
    n = len(pts); sx = sum(p[0] for p in pts); sy = sum(p[1] for p in pts)
    sxx = sum(p[0] ** 2 for p in pts); sxy = sum(p[0] * p[1] for p in pts)
    b = (n * sxy - sx * sy) / (n * sxx - sx * sx); a = (sy - b * sx) / n
    pk = max(p[2] - p[1] for p in pts)
    print(f"fit: load mean = {a:.1f} + {b*1000:.1f} mW/MHz;  peak-mean margin {pk:.1f} W")
    for lim in (62.0, 64.0):
        print(f"  mean {lim:.0f} W (peak ~{lim+pk:.1f} W) at {(lim - a) / b:.0f} MHz")
