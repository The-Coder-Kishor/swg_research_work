#!/usr/bin/env python3
"""Build reports/swg_report.html from reports/swg_report.src.html + reports/data/history.json + the layout analysis
(out/layout/<run>/*.csv from tcl/layout_analysis.tcl). Also writes reports/data/layout_summary.json.
   python3 tools/make_report.py [--layout out/layout/wk] [--ljob 147170]  (run tools/make_microarch.py first: it writes reports/img/wk_layout_*.svg)"""
import argparse, collections, csv, datetime, json, math, os, re, statistics, subprocess

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser()
ap.add_argument("--layout", default=os.path.join(R, "out/layout/wk"))
ap.add_argument("--ljob", default="147170")
a = ap.parse_args()
XB, YB = 32, 8          # display bin in RPM units (x is ~4x finer than y in RPM; this gives near-square clock regions)
SRC_BIN = 8             # bin size used by layout_analysis.tcl


def rd(name):
    return list(csv.DictReader(open(os.path.join(a.layout, name))))


def rebin(bx, by):
    return int(bx) * SRC_BIN // XB, int(by) * SRC_BIN // YB


def layout():
    sites, cells, bbox, paths, crs = rd("sites.csv"), rd("cells.csv"), rd("bbox.csv"), rd("paths.csv"), rd("cr.csv")
    cap = collections.defaultdict(lambda: [0, 0, 0, 0, 0])   # SLICE RAMB36 DSP URAM HBM
    K = {"SLICE": 0, "RAMB36": 1, "DSP": 2, "URAM": 3, "HBM": 4}
    for s in sites:
        if s["kind"] in K:
            cap[rebin(s["bx"], s["by"])][K[s["kind"]]] += int(s["count"])
    gw = max(b[0] for b in cap) + 1
    gh = max(b[1] for b in cap) + 1
    # cells: per bin per group LUT-ish and hard blocks
    lut = collections.defaultdict(lambda: collections.Counter())   # bin -> group -> LUT
    allc = collections.defaultdict(lambda: collections.Counter())  # bin -> group -> all cells
    hard = collections.defaultdict(lambda: [0, 0, 0])
    kinds_lut = {"LUT", "LUTRAM", "SRL"}
    for c in cells:
        b = rebin(c["bx"], c["by"]); n = int(c["count"]); g = c["group"]; k = c["kind"]
        allc[b][g] += n
        if k in kinds_lut:
            lut[b][g] += n
        if k in ("RAMB36", "RAMB18"):
            hard[b][0] += n if k == "RAMB36" else n / 2
        elif k == "DSP":
            hard[b][1] += n
        elif k == "URAM":
            hard[b][2] += n

    def owner(g):
        m = re.match(r"cu(\d+)/", g)
        return f"cu{m.group(1)}" if m else g

    own, dens, hover, engbins, mix = [], [], [], [], []
    fills = sorted({g for b in allc for g in allc[b] if "FillTask" in g},
                   key=lambda g: (int(re.match(r"cu(\d+)", g).group(1)), int(re.search(r"FillTask_(\d+)", g).group(1))))
    fidx = {g: i for i, g in enumerate(fills)}
    for b, gc in allc.items():
        oc = collections.Counter()
        for g, n in gc.items():
            oc[owner(g)] += n
        tot = sum(oc.values())
        o, n = oc.most_common(1)[0]
        cuc = [(k, v) for k, v in oc.most_common() if k.startswith("cu")]
        if len(cuc) >= 2 and sum(v for _, v in cuc) >= 0.5 * tot:
            mix.append((cuc[0][0], cuc[1][0], cuc[1][1] / (cuc[0][1] + cuc[1][1])))
        own.append([b[0], b[1], o, round(n / tot, 2)])
        capl = cap[b][0] * 8
        lu = sum(lut[b].values())
        if capl:
            dens.append([b[0], b[1], round(min(1.5, lu / capl), 2)])
        fc = {g: n for g, n in gc.items() if g in fidx}
        if fc:
            fg, fn = max(fc.items(), key=lambda t: t[1])
            engbins.append([b[0], b[1], fidx[fg], round(fn / tot, 2)])
        top = ", ".join(f"{g} {n:,}" for g, n in gc.most_common(4))
        lt = f"{lu:,} LUT cells on {capl:,} LUT6 sites ({lu / capl:.2f} per site; 2 can share a fractured LUT6)\n" if capl else ""
        hover.append([b[0], b[1], lt + "cells by owner: " + top])
    hardl = [[b[0], b[1], round(v[0], 1), v[1], v[2]] for b, v in hard.items() if any(v)]
    capl = [[b[0], b[1], v[0], v[1], v[2], v[3], v[4]] for b, v in cap.items()]
    # clock regions
    cr = []
    for c in crs:
        bx0, by0 = int(c["x0"]) // XB, int(c["y0"]) // YB
        bx1, by1 = int(c["x1"]) // XB, int(c["y1"]) // YB
        cr.append({"cr": c["cr"], "bx0": bx0, "by0": by0, "bx1": bx1, "by1": by1, "slr": int(c["slr"])})
    slr1_y0 = min(int(c["y0"]) for c in crs if c["slr"] == "1")
    crslr = {c["cr"]: int(c["slr"]) for c in crs}
    # groups
    G = {}
    for r in bbox:
        G[r["group"]] = {"g": r["group"], "cells": int(r["cells"]), "cx": float(r["cx"]), "cy": float(r["cy"]),
                         "x0": int(r["x0"]), "y0": int(r["y0"]), "x1": int(r["x1"]), "y1": int(r["y1"]),
                         "ncr": int(r["ncr"]), "crs": r["crs"], "slr": "/".join(sorted({f"SLR{crslr[c]}" for c in r["crs"].split() if c in crslr}))}
    engines = []
    for g in fills:
        e = dict(G[g]); e["x0"] //= 1; engines.append(e)
    # bbox for the drawing must be in display bins: keep RPM and let the page divide; page divides by L.bin for both
    # axes, so convert to a common unit: x in RPM/XB*YB  -> store scaled so that /bin gives the display bin
    for e in engines:
        for k in ("x0", "x1"):
            e[k] = round(e[k] / XB * YB)
    cus = sorted({int(re.match(r"cu(\d+)", g).group(1)) for g in G if g.startswith("cu")})
    # paths
    P = []
    for p in paths:
        try:
            sx, sy, ex, ey = (int(p[k]) for k in ("sx", "sy", "ex", "ey"))
        except ValueError:
            continue
        span = abs(sx - ex) // 4 + abs(sy - ey)   # rough: 4 RPM-x per RPM-y (as the display bins)
        def refine(name, g):
            if not g.endswith("ctrl_other"):
                return g
            m = re.search(r"/(outs_\d+_\d+|beats|rws_\d+|qws_\d+|qls_\d+|[a-z]+_\d+_\d+)_U/", name) or re.search(r"(gmem\d)_m_axi", name)
            return g.replace("ctrl_other", m.group(1)) if m else g
        p["sg"], p["eg"] = refine(p["start"], p["sg"]), refine(p["end"], p["eg"])
        P.append({"slack": float(p["slack"]), "delay": float(p["delay"]), "levels": int(p["levels"]), "fo": int(p["maxfanout"]),
                  "sg": p["sg"], "eg": p["eg"], "sx": round(sx / XB * YB), "sy": sy, "ex": round(ex / XB * YB), "ey": ey, "span": span,
                  "start": p["start"], "end": p["end"]})
    P.sort(key=lambda p: p["slack"])
    flags = analyse(G, engines, P, dens, own, hard, cap, cr, crslr, cus, slr1_y0, mix)
    summ = {"bin": YB, "xbin": XB, "grid": {"w": gw, "h": gh}, "cap": capl, "owner": own, "density": dens, "hard": hardl, "hover": hover,
            "engbins": engbins, "engines": engines, "cr": cr, "slrY": slr1_y0 // YB - 1, "cus": cus, "paths": P[:300], "flags": flags}
    return summ


def analyse(G, engines, P, dens, own, hard, cap, cr, crslr, cus, slr1_y0, mix=()):
    F = []
    # 1. CU spread across SLRs
    for cu in cus:
        parts = [g for g in G.values() if g["g"].startswith(f"cu{cu}/")]
        slrs = collections.Counter()
        for g in parts:
            for s in g["slr"].split("/"):
                if s:
                    slrs[s] += g["cells"]
        if len(slrs) > 1:
            tot = sum(slrs.values())
            minor = min(slrs.values())
            F.append({"sev": "high" if minor / tot > 0.05 else "med", "title": f"CU {cu} spans both SLRs",
                      "detail": f"Cells of CU {cu} by SLR: " + ", ".join(f"{k} {v:,}" for k, v in sorted(slrs.items())) +
                      f" ({100 * minor / tot:.1f} % on the minority side). Every signal between those parts crosses SLLs (~1 ns each)."})
    # 2. engine scatter
    ncr = [e["ncr"] for e in engines]
    med = statistics.median(ncr) if ncr else 0
    for e in engines:
        area = (e["x1"] - e["x0"]) * (e["y1"] - e["y0"])
        e["area"] = area
    areas = [e["area"] for e in engines]
    amed = statistics.median(areas) if areas else 0
    for e in engines:
        why = []
        if "/" in e["slr"]:
            why.append("crosses the SLR boundary")
        if e["ncr"] >= med + 2:
            why.append(f"spans {e['ncr']} clock regions (median {med:g})")
        if e["area"] > 1.6 * amed:
            why.append(f"bounding box {e['area'] / amed:.1f}x the median engine")
        if why:
            F.append({"sev": "high" if "crosses the SLR boundary" in why else "med", "title": f"{e['g']} is scattered",
                      "detail": "; ".join(why) + f". Regions: {e['crs']}. A scattered fill stretches its PE chain and its broadcast nets (the in_tok token, the words-FIFO address) across the chip."})
    # 3. walkers far from their fill
    for e in engines:
        m = re.match(r"(cu\d+)/FillTask_(\d+)", e["g"])
        cu, b = m.group(1), m.group(2)
        for g in G.values():
            if g["g"].startswith(cu + "/") and re.search(rf"WalkTask_{b}_\d", g["g"]):
                d = abs(g["cx"] - e["cx"] * 1) / 4 + abs(g["cy"] - e["cy"])
                if d > 120:
                    F.append({"sev": "med", "title": f"{g['g']} sits far from its fill",
                              "detail": f"Centroid distance ~{d:.0f} RPM-y units (a clock region is ~124). The walker reads the fill's pointer store every cycle, so the BRAM read path gets long."})
    # 4. density hot spots
    hot = [d for d in dens if d[2] > 1.0]
    if hot:
        bycr = collections.Counter()
        for bx, by, d in hot:
            for c in cr:
                if c["bx0"] <= bx <= c["bx1"] and c["by0"] <= by <= c["by1"]:
                    bycr[c["cr"]] += 1
        F.append({"sev": "med", "title": f"{len(hot)} of {len(dens)} bins hold more LUT cells than LUT6 sites",
                  "detail": "Over-full bins by clock region: " + ", ".join(f"{k} {v}" for k, v in bycr.most_common(8)) +
                  ". There the placer paired LUTs into fractured LUT6s; dense packing raises local routing demand, and most of each worst path's delay is routing."})
    # 5. BRAM saturation per clock region
    crb = collections.defaultdict(lambda: [0, 0])
    for b, v in cap.items():
        for c in cr:
            if c["bx0"] <= b[0] <= c["bx1"] and c["by0"] <= b[1] <= c["by1"]:
                crb[c["cr"]][1] += v[1]
                crb[c["cr"]][0] += hard.get(b, [0, 0, 0])[0]
                break
    full = sorted([(k, u, t) for k, (u, t) in crb.items() if t and u / t > 0.9], key=lambda x: -x[1] / x[2])
    if full:
        F.append({"sev": "med", "title": f"{len(full)} clock regions with BRAM over 90 % used",
                  "detail": ", ".join(f"{k} {u:.0f}/{t}" for k, u, t in full[:10]) +
                  ". Engines whose store cannot fit in their own region reach into the next one; this is the BRAM wall that stopped 20 engines."})
    # 6. paths
    if P:
        cross = [p for p in P[:200] if p["sg"] != p["eg"]]
        fo = [p for p in P[:200] if p["fo"] >= 64]
        long_ = sorted(P[:200], key=lambda p: -p["span"])[:5]
        F.append({"sev": "med" if P[0]["slack"] > -0.2 else "high", "title": "What limits the clock",
                  "detail": f"Worst slack {P[0]['slack']:.3f} ns at the 300 MHz target. Of the worst 200 paths, {len(fo)} carry a net with fanout >= 64 and {len(cross)} cross module boundaries. "
                  f"Longest of them span {', '.join(str(p['span']) for p in long_)} RPM-y units ({long_[0]['sg']} -> {long_[0]['eg']})."})
        grp = collections.Counter(p["eg"] for p in P[:200])
        F.append({"sev": "low", "title": "Where the worst 200 paths end",
                  "detail": ", ".join(f"{g} {n}" for g, n in grp.most_common(8)) + "."})
        def kind(name):
            for rx, k in ((r"/words_\d+_\d+_U/", "words FIFO (fill -> walker)"), (r"/outs_\d+_\d+_U/", "outs FIFO (walker -> Gather)"),
                          (r"/FillTask_\d+_U0/", "fill"), (r"/WalkTask_\d+_\d+_U0/", "walker"), (r"m_axi", "m_axi"),
                          (r"/beats_U/|/Gather", "Gather/beats"), (r"/(rws|qws|qls)_\d+_U/", "loader FIFOs")):
                if re.search(rx, name):
                    return k
            return "other"
        cls = collections.Counter((kind(p["start"]), kind(p["end"])) for p in P[:200])
        lp = long_[0]
        F.append({"sev": "med", "title": "What the worst 200 paths are",
                  "detail": "; ".join(f"{a} -> {b}: {n}" for (a, b), n in cls.most_common(6)) +
                  f". The longest is {lp['start'].split('/')[-2]} -> {lp['end'].split('/')[-2]} inside {lp['sg']}: one logic level, fanout {lp['fo']}, from RPM x {lp['sx'] * XB // YB} to {lp['ex'] * XB // YB}, i.e. a broadcast stretched across a scattered engine."})
    # 6b. CUs interleaved with each other
    pairs = collections.Counter(); deep = collections.Counter()
    for a, b, sh in mix:
        k = tuple(sorted((a, b)))
        pairs[k] += 1
        if sh >= 0.25:
            deep[k] += 1
    for (a, b), n in deep.most_common(3):
        if n >= 100:
            F.append({"sev": "med", "title": f"CU {a[2:]} and CU {b[2:]} are interleaved",
                      "detail": f"{n} bins hold substantial cells of both (the smaller one at least 25 %). The two CUs share no logic, so interleaving only lengthens each one's nets and mixes their routing. A soft pblock per CU (half an SLR each) would keep them apart; earlier floorplans (C1, hbp) lost clock, so this needs an A/B build."})
    # 7. distance to HBM for SLR1 CUs
    for cu in cus:
        parts = [g for g in G.values() if g["g"].startswith(f"cu{cu}/")]
        tot = sum(g["cells"] for g in parts)
        cy = sum(g["cy"] * g["cells"] for g in parts) / tot
        if cy > slr1_y0:
            F.append({"sev": "low", "title": f"CU {cu} sits in SLR1, away from the HBM",
                      "detail": f"Centroid at RPM y {cy:.0f}; the HBM stacks and the switch are at the bottom of SLR0 (y 0). Its four AXI masters cross the SLR boundary through the shell's register slices; that is fixed latency, not a clock limiter (the loaders tolerate it)."})
    return F


def main():
    H = json.load(open(os.path.join(R, "reports/data/history.json")))
    H["improvements"] = [
        {"title": "Relinks at a real 330 MHz target (K1-K4)", "cost": "running", "gain": "unknown until routed; every earlier link placed and routed at 300 MHz",
         "detail": "Every link so far targeted the platform's 300 MHz, so no build could report a higher clock (wk's routed ceiling was 300.9). C1-C5 tried 330 through --clock.defaultFreqHz, but a link probe (P3) showed that only labels the CUs: the implementation clock stayed at 300, so C2-C5 are 300-target directive combinations and C1 was cancelled. Only --kernel_frequency sets the implementation clock, and Vitis then writes it at the MMCM's 100 MHz input (F3c's failure). KCLK in build.sh adds a pre-placement hook that re-creates the clock at x33/10. K1 wk, K2 wk2, K3 wk + impx + fanout, K4 wk2 + impx + fanout. Vitis writes min(330, routed ceiling) into the xclbin.",
         "risk": "impx relinks crashed the card on the AXI firewall (P1b); a K3/K4 win must pass a full card run. The card node (node08) is down at the moment, so card runs wait."},
        {"title": "Walker output register (swg_v4_wk2, F6)", "cost": "running", "gain": "removes 48 of wk's worst 200 paths",
         "detail": "The step writes into a register and the outs FIFO is written from it, so its write enable depends only on that register and the FIFO's full flag. csim and cosim pass. The CU built on its own closes at 388 MHz (wk: 358) at the same area. The chip build at 300 is running, and the XO is in K2 and K4 at a real 330 target.",
         "risk": "The next path class (shell boundary, fill) may set the same clock."},
        {"title": "Placer directives and an HLS 340 MHz target (F5a-d)", "cost": "running", "gain": "unknown; WNS at 300 shows the ceiling",
         "detail": "CLB sites are 88-92 % occupied at only 59 % LUT because SSI_SpreadLogic_high spreads the logic. Explore, ExtraTimingOpt and AltSpreadLogic_medium (F5a-c) try placements that pack instead; F5d schedules the HLS for 340 MHz (more pipeline registers). F5a (Explore) routed with a 300.8 MHz ceiling, the same as the default. Winners get relinked at a real 330 target.",
         "risk": "More registers cost FFs and power; placement results move by ~3 % from run to run."},
        {"title": "Spend the power headroom up to 75 W", "cost": "per build", "gain": "~+24 % dynamic power available",
         "detail": "With the guard at the card's 75 W rating, wk at 300 MHz sustains 65.8 W (P2): ~9 W left, i.e. ~+24 % dynamic power for more clock or more PEs, at ~31 pJ per cell.",
         "risk": "Leakage rises with temperature; P2 already peaked at 5.23 A."},
        {"title": "Fewer FFs and LUTs per PE", "cost": "weeks", "gain": "denser engines: shorter nets or more engines",
         "detail": "The fill is ~88 % of an engine's LUT and ~96 % of its FF (68 LUT + 121 FF per PE), and the limit is CLB sites and routing, not LUT count. Moving cell adds and compares into the idle DSPs (66 % free) and trimming C-slow registers would let engines pack denser.",
         "risk": "DSP-mapped logic can set a new critical path; every exactness gate must be rerun."},
        {"title": "Lower the energy per cell: drop the C-slow and widen to 24 engines", "cost": "weeks", "gain": "~1.31 TCUPS at ~52 W (estimate)",
         "detail": "Without C-slow the cell closes ~220 MHz on chip but needs fewer FFs per PE (clocks and signals are ~16 W of the chip's dynamic power) and half the pointer store. 24 engines x 220 MHz gives ~1.31 TCUPS, at an estimated ~52 W.",
         "risk": "Estimate only. Every v4 change (credit FIFO, walkers, rl pointers, wk packet register) must be ported to the single-stream fill; more engines failed placement or routing so far (mixed build, wf2)."},
        {"title": "Lower the card's temperature", "cost": "lab", "gain": "~0.35 W per degree C",
         "detail": "Leakage rose ~5 W between 39 and 53 C. Better airflow in node08 buys power headroom that every other step can spend.",
         "risk": "Not under our control."},
        {"title": "Cheaper max tracker", "cost": "1-2 weeks", "gain": "~1.5 W",
         "detail": "The 128 DSPs per engine are lean already; only the max lanes (~1.5 W chip-wide) could go. Worth it as one of several small energy savings.",
         "risk": "The DSP carry sets the clock; re-timing it may cost MHz."},
    ]
    L = layout() if os.path.exists(os.path.join(a.layout, "cells.csv")) else {}
    if L:
        json.dump({k: L[k] for k in ("engines", "flags", "cr", "cus")} | {"paths": L["paths"][:50]}, open(os.path.join(R, "reports/data/layout_summary.json"), "w"), indent=1)
    git = subprocess.run(["git", "-C", R, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    s = open(os.path.join(R, "reports/swg_report.src.html")).read()
    js = lambda o: json.dumps(o, separators=(",", ":")).replace("</", "<\\/")
    s = s.replace("__HISTORY__", js(H)).replace("__LAYOUT__", js(L)).replace("__DATE__", datetime.date.today().isoformat()) \
         .replace("__GIT__", git).replace("__LJOB__", a.ljob)
    for v in ("owner", "engine", "density", "hard"):      # static layout images, written by tools/make_microarch.py
        f = os.path.join(R, f"reports/img/wk_layout_{v}.svg")
        if os.path.exists(f):
            import base64
            s = s.replace(f"__IMG_{v.upper()}__", "data:image/svg+xml;base64," + base64.b64encode(open(f, "rb").read()).decode())
    out = os.path.join(R, "reports/swg_report.html")
    open(out, "w").write(s)
    print(out, f"{len(s) / 1e6:.2f} MB", "layout" if L else "NO layout")


if __name__ == "__main__":
    main()
