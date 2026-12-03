#!/usr/bin/env python3
"""Hard-block placement (hbp), RapidLayout-style: give every fill engine a compact, contiguous set of BRAM and DSP
sites, keep Vivado's relative arrangement of the blocks inside the engine, and let Vivado place everything else.

Input : <export_dir>/cells.tsv, sites.tsv from tcl/hbp_export.tcl (run on a placed checkpoint; its placement is the
        seed for each engine's internal arrangement and for which side of each cut an engine goes).
Output: <locs.tcl> with place_cell + IS_LOC_FIXED for the fill engines' RAMB36 / DSP48E2 cells, and a report.

Method
  1. Per SLR region (chip: pblock_dynamic_SLR<s>, CU k -> SLR (k-1) % 2 as in link.cfg; ooc: the clock regions the
     CU already uses), free RAMB36 sites are split among the engines by recursive balanced bisection: each cut is
     along the longer side of the current box, engines are ordered by their current centroid on that axis, so a CU's
     engines and each engine's neighbours stay together.
  2. DSP sites follow the same cuts (geometric cut taken from the BRAM cut; falls back to a count cut if one side is
     short), then each engine keeps the DSPs nearest its BRAM centroid.
  3. Inside an engine, an optimal assignment (Hungarian) maps each block's position, normalised to the engine's
     current bounding box, onto the new sites normalised to the new box: Vivado's topology, compacted.
Usage: python3 tools/hbp_place.py <export_dir> <locs.tcl> [--mode chip|ooc] [--engines-only]
"""
import re, sys, math, collections, argparse

def hungarian(cost):
    """Min-cost assignment, rows <= cols. cost: list of lists. Returns col index per row."""
    n, m = len(cost), len(cost[0])
    INF = float("inf")
    u = [0.0] * (n + 1); v = [0.0] * (m + 1); p = [0] * (m + 1); way = [0] * (m + 1)
    for i in range(1, n + 1):
        p[0] = i; j0 = 0
        minv = [INF] * (m + 1); used = [False] * (m + 1)
        while True:
            used[j0] = True; i0 = p[j0]; delta = INF; j1 = -1
            ci = cost[i0 - 1]
            for j in range(1, m + 1):
                if not used[j]:
                    cur = ci[j - 1] - u[i0] - v[j]
                    if cur < minv[j]: minv[j] = cur; way[j] = j0
                    if minv[j] < delta: delta = minv[j]; j1 = j
            for j in range(m + 1):
                if used[j]: u[p[j]] += delta; v[j] -= delta
                else: minv[j] -= delta
            j0 = j1
            if p[j0] == 0: break
        while True:
            j1 = way[j0]; p[j0] = p[j1]; j0 = j1
            if j0 == 0: break
    res = [0] * n
    for j in range(1, m + 1):
        if p[j]: res[p[j] - 1] = j - 1
    return res

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exp"); ap.add_argument("out")
    ap.add_argument("--mode", default="chip", choices=["chip", "ooc"])
    a = ap.parse_args()
    sites = {}
    for l in open(f"{a.exp}/sites.tsv"):
        s, t, x, y, cr, slr, pb, used = l.rstrip("\n").split("\t")
        sites[s] = dict(t=t, x=float(x), y=float(y), cr=cr, slr=slr, pb=pb, used=used == "1")
    eng = collections.defaultdict(lambda: {"b": [], "d": []})   # (cu, e) -> blocks
    for l in open(f"{a.exp}/cells.tsv"):
        c, ref, loc = l.rstrip("\n").split("\t")
        m = re.search(r"FillTask_(\d+)_U0/", c)
        if not m or ref not in ("RAMB36E2", "DSP48E2") or loc not in sites: continue
        cu = re.search(r"seq_align_multiple_static_(\d+)", c)
        key = (int(cu.group(1)) if cu else 1, int(m.group(1)))
        eng[key]["b" if ref == "RAMB36E2" else "d"].append((c, loc))
    mine = {loc for k in eng for t in "bd" for _, loc in eng[k][t]}
    # regions
    regions = collections.defaultdict(list)   # region id -> engine keys
    for k in sorted(eng):
        if a.mode == "chip": regions[f"pblock_dynamic_SLR{(k[0] - 1) % 2}"].append(k)
        else: regions["ooc"].append(k)
    lines, rep = [], []
    for rid, keys in regions.items():
        if a.mode == "chip":
            ok = lambda s: sites[s]["pb"] == rid and not sites[s]["used"]
        else:
            crs = {sites[loc]["cr"] for k in keys for t in "bd" for _, loc in eng[k][t]}
            ok = lambda s: sites[s]["cr"] in crs and (not sites[s]["used"] or s in mine)
        B = [s for s in sites if sites[s]["t"] == "RAMB36" and ok(s)]
        D = [s for s in sites if sites[s]["t"] == "DSP48E2" and ok(s)]
        need_b = sum(len(eng[k]["b"]) for k in keys); need_d = sum(len(eng[k]["d"]) for k in keys)
        rep.append(f"{rid}: engines {len(keys)} need RAMB36 {need_b} / free {len(B)}, DSP {need_d} / free {len(D)}")
        if need_b > len(B) or need_d > len(D): sys.exit("not enough sites in " + rid + ": " + rep[-1])
        cen = {k: tuple(sum(sites[loc][ax] for t in "bd" for _, loc in eng[k][t]) /
                        (len(eng[k]["b"]) + len(eng[k]["d"])) for ax in "xy") for k in keys}
        leaf = {}
        def split(bs, ds, ks):
            if len(ks) == 1: leaf[ks[0]] = (bs, ds); return
            xs = [sites[s]["x"] for s in bs]; ys = [sites[s]["y"] for s in bs]
            ax = "x" if (max(xs) - min(xs)) >= (max(ys) - min(ys)) else "y"
            ai = 0 if ax == "x" else 1
            ks = sorted(ks, key=lambda k: cen[k][ai])
            h = len(ks) // 2; ka, kb = ks[:h], ks[h:]
            na = sum(len(eng[k]["b"]) for k in ka)
            bs = sorted(bs, key=lambda s: (sites[s][ax], sites[s]["y" if ax == "x" else "x"]))
            spare = len(bs) - sum(len(eng[k]["b"]) for k in ks)
            cut = na + spare * na // max(1, na + sum(len(eng[k]["b"]) for k in kb))   # share spare sites
            ba, bb = bs[:cut], bs[cut:]
            cpos = (sites[ba[-1]][ax] + sites[bb[0]][ax]) / 2
            nda = sum(len(eng[k]["d"]) for k in ka); ndb = sum(len(eng[k]["d"]) for k in kb)
            da = [s for s in ds if sites[s][ax] <= cpos]; db = [s for s in ds if sites[s][ax] > cpos]
            if len(da) < nda or len(db) < ndb:   # geometric cut leaves one side short: cut by count instead
                ds = sorted(ds, key=lambda s: sites[s][ax])
                c2 = max(nda, min(len(ds) - ndb, len(da)))
                da, db = ds[:c2], ds[c2:]
            split(ba, da, ka); split(bb, db, kb)
        split(B, D, keys)
        for k in keys:
            bs, ds = leaf[k]
            bc = (sum(sites[s]["x"] for s in bs) / len(bs), sum(sites[s]["y"] for s in bs) / len(bs))
            for t, pool in (("b", bs), ("d", ds)):
                blk = eng[k][t]
                if not blk: continue
                pool = sorted(pool, key=lambda s: math.hypot(sites[s]["x"] - bc[0], sites[s]["y"] - bc[1]))[:len(blk)]
                def norm(pts):
                    x0 = min(p[0] for p in pts); x1 = max(p[0] for p in pts); y0 = min(p[1] for p in pts); y1 = max(p[1] for p in pts)
                    return [((p[0] - x0) / max(1e-9, x1 - x0), (p[1] - y0) / max(1e-9, y1 - y0)) for p in pts]
                op = norm([(sites[l]["x"], sites[l]["y"]) for _, l in blk])
                npos = norm([(sites[s]["x"], sites[s]["y"]) for s in pool])
                cost = [[(o[0] - q[0]) ** 2 + (o[1] - q[1]) ** 2 for q in npos] for o in op]
                asg = hungarian(cost)
                for (c, _), j in zip(blk, asg): lines.append((c, pool[j]))
            def span(locs):
                xs = [sites[l]["x"] for l in locs]; ys = [sites[l]["y"] for l in locs]
                return f"{max(xs) - min(xs):.0f}x{max(ys) - min(ys):.0f} in {len({sites[l]['cr'] for l in locs})} CR"
            old = [l for t in "bd" for _, l in eng[k][t]]
            new = [s for c, s in lines if re.search(rf"FillTask_{k[1]}_U0/", c) and (a.mode == "ooc" or f"seq_align_multiple_static_{k[0]}/" in c)]
            rep.append(f"  CU{k[0]} engine {k[1]}: old span {span(old)} -> new {span(new)}")
    assert len({s for _, s in lines}) == len(lines), "site used twice"
    with open(a.out, "w") as f:
        f.write("# generated by tools/hbp_place.py from " + a.exp + "\n")
        for i in range(0, len(lines), 200):
            chunk = lines[i:i + 200]
            f.write("place_cell [list " + " ".join(f"{{{c}}} {s}" for c, s in chunk) + "]\n")
        f.write("set_property IS_LOC_FIXED true [get_cells [list " + " ".join(f"{{{c}}}" for c, _ in lines) + "]]\n")
    open(a.out + ".report.txt", "w").write("\n".join(rep) + "\n")
    print("\n".join(rep)); print(f"wrote {len(lines)} placements -> {a.out}")

if __name__ == "__main__":
    main()
