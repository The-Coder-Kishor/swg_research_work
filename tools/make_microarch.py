#!/usr/bin/env python3
"""Build reports/swg_v4_wk_microarch.html from reports/swg_v4_wk_microarch.src.html and the wk layout analysis
(out/layout/wk/*.csv, tcl/layout_analysis.tcl on the R2 relink checkpoint, jobs 147169/147170).
   python3 tools/make_microarch.py [--layout out/layout/wk]"""
import importlib.util, json, os, re, sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
lay = sys.argv[sys.argv.index("--layout") + 1] if "--layout" in sys.argv else os.path.join(R, "out/layout/wk")
sys.argv = ["make_report.py", "--layout", lay]          # make_report parses its args at import; main() is guarded
spec = importlib.util.spec_from_file_location("mr", os.path.join(R, "tools/make_report.py"))
mr = importlib.util.module_from_spec(spec); spec.loader.exec_module(mr)
L = mr.layout()
# walker -> fill centroid links (display units as the engine boxes: x in RPM/XB*YB, y in RPM)
G = {r["group"]: r for r in mr.rd("bbox.csv")}
walk = []
for g, r in G.items():
    m = re.match(r"(cu\d+)/WalkTask_(\d+)_(\d+)$", g)
    if not m or f"{m.group(1)}/FillTask_{m.group(2)}" not in G:
        continue
    f = G[f"{m.group(1)}/FillTask_{m.group(2)}"]
    fx, fy, wx, wy = float(f["cx"]), float(f["cy"]), float(r["cx"]), float(r["cy"])
    walk.append({"g": g, "fx": round(fx / mr.XB * mr.YB, 1), "fy": round(fy, 1), "wx": round(wx / mr.XB * mr.YB, 1), "wy": round(wy, 1),
                 "d": round(abs(wx - fx) / 4 + abs(wy - fy))})
L["walk"] = sorted(walk, key=lambda w: -w["d"])


def svg_view(L, view, title):
    """Static SVG snapshot of one layout view (fixed light palette, so it reads the same anywhere)."""
    GW, GH, S = L["grid"]["w"], L["grid"]["h"], 4
    W, H, top, right = GW * S, GH * S, 30, 260
    pal = ["#0d7a86", "#c2571a", "#6b5bb5", "#2f7d4b"]
    cu = lambda g: pal[(int(g[2:]) - 1) % 4]
    Y = lambda by: top + (GH - 1 - by) * S
    cells = {}
    for bx, by, *_ in L["cap"]:
        cells[(bx, by)] = ("#eef0f2", 1)
    leg = []
    if view == "owner":
        for bx, by, g, f in L["owner"]:
            c = cu(g) if g.startswith("cu") else {"hmss": "#8a939c", "shell": "#2b3440"}.get(g, "#c9cfd5")
            cells[(bx, by)] = (c, round(0.3 + 0.7 * f, 2))
        leg = [(f"CU {k}", pal[k - 1]) for k in (1, 2, 3, 4)] + [("HBM switch", "#8a939c"), ("shell", "#2b3440")]
    elif view == "engine":
        keys = [e["g"] for e in L["engines"]]
        for bx, by, k, f in L["engbins"]:
            cells[(bx, by)] = (cu(keys[k].split("/")[0]), round(0.3 + 0.7 * f, 2))
        leg = [(f"CU {k} fill engines", pal[k - 1]) for k in (1, 2, 3, 4)] + [("walker centroid, line to its fill", "#111214")]
    elif view == "density":
        for bx, by, d in L["density"]:
            c = "#b4373d" if d > 1 else "#e07b2a" if d > .75 else "#d9a845" if d > .5 else "#7fb9c0"
            cells[(bx, by)] = (c, 1)
        leg = [("< 0.5 LUT cells per LUT6 site", "#7fb9c0"), ("0.5-0.75", "#d9a845"), ("0.75-1.0", "#e07b2a"), ("> 1.0 (LUT pairs)", "#b4373d")]
    else:
        for bx, by, rb, ds, ur in L["hard"]:
            c = "#0d7a86" if rb else "#c2571a" if ds else "#6b5bb5"
            cells[(bx, by)] = (c, 1)
        leg = [("block RAM used", "#0d7a86"), ("DSP used", "#c2571a"), ("URAM used", "#6b5bb5")]
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W + right} {H + top + 8}" font-family="Helvetica,Arial,sans-serif">',
         f'<rect width="{W + right}" height="{H + top + 8}" fill="#ffffff"/><rect x="0" y="{top}" width="{W}" height="{H}" fill="#f7f8f9"/>',
         f'<text x="2" y="18" font-size="15" font-weight="600" fill="#111214">{title}</text>']
    for by in range(GH):                     # run-length merge per row
        bx = 0
        while bx < GW:
            v = cells.get((bx, by))
            if not v:
                bx += 1; continue
            n = 1
            while cells.get((bx + n, by)) == v:
                n += 1
            o.append(f'<rect x="{bx * S}" y="{Y(by)}" width="{n * S}" height="{S}" fill="{v[0]}"' + (f' fill-opacity="{v[1]}"' if v[1] < 1 else "") + "/>")
            bx += n
    for c in L["cr"]:
        o.append(f'<rect x="{c["bx0"] * S}" y="{Y(c["by1"])}" width="{(c["bx1"] - c["bx0"] + 1) * S}" height="{(c["by1"] - c["by0"] + 1) * S}" fill="none" stroke="#55595f" stroke-width=".6" stroke-opacity=".7"/>')
        o.append(f'<text x="{c["bx0"] * S + 3}" y="{Y(c["by1"]) + 11}" font-size="9" fill="#55595f">{c["cr"]}</text>')
    ys = Y(L["slrY"])
    o.append(f'<line x1="0" y1="{ys}" x2="{W}" y2="{ys}" stroke="#e24600" stroke-width="2" stroke-dasharray="8 5"/>')
    o.append(f'<text x="{W - 4}" y="{ys - 4}" font-size="11" text-anchor="end" fill="#e24600">SLR1 above / SLR0 below</text>')
    b = L["bin"]
    if view in ("owner", "density"):
        for p in L["paths"][:60]:
            x1, y1, x2, y2 = p["sx"] / b * S, Y(p["sy"] / b) + S / 2, p["ex"] / b * S, Y(p["ey"] / b) + S / 2
            o.append(f'<line x1="{x1:.0f}" y1="{y1:.0f}" x2="{x2:.0f}" y2="{y2:.0f}" stroke="#b4373d" stroke-width="1.3"/><circle cx="{x2:.0f}" cy="{y2:.0f}" r="2.2" fill="#b4373d"/>')
        leg.append(("worst 60 setup paths (start to dot)", "#b4373d"))
    if view == "engine":
        for e in L["engines"]:
            o.append(f'<rect x="{e["x0"] / b * S:.0f}" y="{Y(e["y1"] / b):.0f}" width="{(e["x1"] - e["x0"]) / b * S:.0f}" height="{(e["y1"] - e["y0"]) / b * S:.0f}" fill="none" stroke="{cu(e["g"].split("/")[0])}" stroke-width="1.2" stroke-dasharray="4 3"/>')
        for w in L["walk"]:
            x1, y1, x2, y2 = w["fx"] / b * S, Y(w["fy"] / b), w["wx"] / b * S, Y(w["wy"] / b)
            far = w["d"] > 120
            o.append(f'<line x1="{x1:.0f}" y1="{y1:.0f}" x2="{x2:.0f}" y2="{y2:.0f}" stroke="#111214" stroke-width="{1.6 if far else .8}"' + ("" if far else ' stroke-opacity=".5"') + f'/><circle cx="{x2:.0f}" cy="{y2:.0f}" r="{3 if far else 2}" fill="{"#e24600" if far else "#111214"}"/>')
        leg.append(("walker > 1 clock region from its fill", "#e24600"))
    ly = top + 6
    for n, c in leg:
        o.append(f'<rect x="{W + 12}" y="{ly}" width="12" height="12" fill="{c}"/><text x="{W + 30}" y="{ly + 10}" font-size="11" fill="#111214">{n}</text>')
        ly += 20
    o.append("</svg>")
    o = [x.replace(">< ", ">&lt; ").replace(">> ", ">&gt; ") for x in o]
    return "".join(o)


import base64
os.makedirs(os.path.join(R, "reports/img"), exist_ok=True)
IMG = {}
for v, t in (("owner", "wk routed layout: owner of each area"), ("engine", "wk routed layout: fill engines and walker placement"),
             ("density", "wk routed layout: LUT cells per LUT6 site"), ("hard", "wk routed layout: block RAM, DSP and URAM in use")):
    sv = svg_view(L, v, t)
    open(os.path.join(R, f"reports/img/wk_layout_{v}.svg"), "w").write(sv)
    IMG[v] = "data:image/svg+xml;base64," + base64.b64encode(sv.encode()).decode()
src = open(os.path.join(R, "reports/swg_v4_wk_microarch.src.html")).read()
for v, uri in IMG.items():
    src = src.replace(f"__IMG_{v.upper()}__", uri)
out = os.path.join(R, "reports/swg_v4_wk_microarch.html")
import paper_figs
src = paper_figs.figs(R, paper_figs.number(src))
s = src.replace("__LAYOUT__", json.dumps(L, separators=(",", ":")).replace("</", "<\\/"))
open(out, "w").write(s)
print(out, f"{len(s) / 1e6:.2f} MB", len(L["owner"]), "bins", len(walk), "walkers")
