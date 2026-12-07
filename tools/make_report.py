#!/usr/bin/env python3
"""Build reports/swg_report.html from reports/swg_report.src.html + reports/data/history.json + the layout analysis
(out/layout/<run>/*.csv from tcl/layout_analysis.tcl). Also writes reports/data/layout_summary.json.
   python3 tools/make_report.py [--layout out/layout/rl_impx] [--ljob 146313]"""
import argparse, collections, csv, datetime, json, math, os, re, statistics, subprocess

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser()
ap.add_argument("--layout", default=os.path.join(R, "out/layout/rl_impx_d"))
ap.add_argument("--ljob", default="146320")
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
                  ". There the placer paired LUTs into fractured LUT6s; dense packing raises local routing demand, and the worst paths are 74-80 % route delay."})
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
    # pending mixed build: record its live state at generation time
    try:
        log = open(os.path.join(R, "logs/swg_build-146293.out")).read()
        if "BUILD_DONE" in log:
            st = "built (see RUNS.md for its card run)"
        elif re.search(r"ERROR|FAILED", log):
            st = "failed in implementation"
        else:
            ph = re.findall(r"Phase [\d.]+ [^\n]+", log)
            st = f"still in routing ({ph[-1].strip()})" if ph else "still building"
    except OSError:
        st = "pending"
    for e in H["experiments"]:
        if e["id"] == "M7_mixed":
            e["status_text"] = st
    H["improvements"] = [
        {"title": "Lower the energy per cell: drop the C-slow and widen to 24 engines", "cost": "weeks", "gain": "~1.31 TCUPS at ~52 W (estimate)",
         "detail": "Since M9 the binding limit is power (65.1 W sustained at full clock), so the main lever is joules per cell. Without C-slow the cell closes ~220 MHz on chip but needs ~70-130 fewer FFs per PE (clocks and signals are ~16 W of the chip's dynamic power) and half the pointer store. 24 engines x 220 MHz gives ~1.31 TCUPS, at an estimated ~52 W.",
         "risk": "Estimate only. Every v4 change (credit FIFO, walkers, rl pointers) must be ported to the single-stream fill; LUT may cap at ~22 engines."},
        {"title": "Lower the card's temperature", "cost": "lab", "gain": "~0.35 W per degree C",
         "detail": "Leakage rose ~5 W between 39 and 53 C. Better airflow in node08 buys power headroom that every other step can spend.",
         "risk": "Not under our control."},
        {"title": "Cheaper max tracker", "cost": "1-2 weeks", "gain": "~1.5 W (~2 % more clock under the cap)",
         "detail": "The 128 DSPs per engine are lean already; only the max lanes (~1.5 W chip-wide) could go. Worth it as one of several small energy savings.",
         "risk": "The DSP carry sets the clock; re-timing it may cost MHz."},
        {"title": "Finish the mixed 20-engine build (4 x NB4 + 2 x NB2)", "cost": "days", "gain": "~0 % under the 66 W cap (+20-25 % only if power allowed)",
         "detail": "Link 146293 is in routing. 16 engines at full clock already draw 65.1 W sustained, so 20 engines must run near 235 MHz to stay under the cap: about the same 1.16 TCUPS. It pays only together with a lower energy per cell. Run it guarded with a clock ramp to measure its real watts per engine-MHz.",
         "risk": "Routing congestion in the HBM switch (2 x 10 CUs failed with 41k overlaps); power is the binding limit."},
        {"title": "Fix the words-FIFO address broadcast", "cost": "1-2 weeks", "gain": "+3-6 % clock, but only usable with power headroom",
         "detail": "The worst paths (79 of the worst 200 in the layout analysis, and the top of the build's own report) start at the address register (fanout ~100) of the SRL-based words FIFO between each fill and its walker, pass its SRL16E storage and 6 LUT levels, and end in the walker's word registers; the next 60 go from walker to its output FIFO. A registered-output FIFO (LUTRAM with an output register), or one address copy per 32-bit slice, removes the fanout and the SRL read from the path. A faster clock on today's design would cross the 66 W guard, so this helps a lower-energy design, or more engines at the same clock.",
         "risk": "More FFs and power per engine; may only move the critical path into the walker or the DSP carry."},
        {"title": "Pblock each engine next to its BRAM columns", "cost": "1 week", "gain": "+2-5 % clock, steadier closure (same power caveat)",
         "detail": "A soft pblock per engine sized to its 48 RAMB36 (plus its walkers) keeps the store reads local; shorter wires also switch less capacitance, so it may save a little power too. Earlier hard-block placement (hbp) hurt because it forced bisected regions; a per-engine pblock aligned to whole BRAM columns is a milder constraint. The layout analysis shows why: engines span 6-15 clock regions (median 10), 6 walkers sit more than a clock region from their fill, and the two CUs of each SLR interleave.",
         "risk": "Earlier floorplans (C1, hbp) lost clock; must be checked OOC first."},
        {"title": "Overclock rl to 300 MHz", "cost": "hours", "gain": "none under the cap (+2 % only with headroom)",
         "detail": "rl closed at 293.5 MHz and a kernel clock change is a one-line xclbin edit, but at 293 MHz the card already draws 65.1 W sustained; 300 MHz would be ~66.5 W, over the 66 W guard.",
         "risk": "Outside timing sign-off and over the power guard; the last 300 MHz builds also tripped the AXI firewall."},
    ]
    L = layout() if os.path.exists(os.path.join(a.layout, "cells.csv")) else {}
    if L:
        json.dump({k: L[k] for k in ("engines", "flags", "cr", "cus")} | {"paths": L["paths"][:50]}, open(os.path.join(R, "reports/data/layout_summary.json"), "w"), indent=1)
    git = subprocess.run(["git", "-C", R, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    s = open(os.path.join(R, "reports/swg_report.src.html")).read()
    js = lambda o: json.dumps(o, separators=(",", ":")).replace("</", "<\\/")
    s = s.replace("__HISTORY__", js(H)).replace("__LAYOUT__", js(L)).replace("__DATE__", datetime.date.today().isoformat()) \
         .replace("__GIT__", git).replace("__LJOB__", a.ljob)
    out = os.path.join(R, "reports/swg_report.html")
    open(out, "w").write(s)
    print(out, f"{len(s) / 1e6:.2f} MB", "layout" if L else "NO layout")


main()
