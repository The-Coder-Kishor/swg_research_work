"""Paper-form helpers for tools/make_microarch.py (2026-12-10).

number(src): numbers the <section data-part=...> blocks in document order (appendices get data-app letters),
fills each "§ ·" section label, resolves {{id}} cross-references, alternates band shading and builds the grouped
table of contents into <ul id="toc">. figs(R): the generated SVG figures (journey, comparison bars, DP-HLS vs
swg_v4 timeline, host sequence) and the stock DP-HLS 256 bp result (S1/S2) if its card run exists.
"""
import glob, json, math, os, re
from datetime import date


def number(s):
    secs = list(re.finditer(r'<section class="band( al)?" id="([a-z0-9]+)" data-part="([A-Za-z]+)"( data-app="([A-Z])")?>', s))
    num, order, n = {}, [], 0
    for m in secs:
        sid, part, app = m.group(2), m.group(3), m.group(5)
        if app: num[sid] = app
        else: n += 1; num[sid] = str(n)
        order.append((sid, part, app))
    # band shading alternates; header is shaded, so the first section is plain
    out, last = [], 0
    for k, m in enumerate(secs):
        sid, part, app = order[k]
        out.append(s[last:m.start()])
        cls = "band al" if k % 2 else "band"
        tag = f'<section class="{cls}" id="{sid}" data-part="{part}"' + (f' data-app="{app}"' if app else "") + ">"
        end = secs[k + 1].start() if k + 1 < len(secs) else len(s)
        body = s[m.end():end]
        lab = ("Appendix " + app) if app else num[sid]
        body = body.replace('<span class="sec-n">§ · ', f'<span class="sec-n">{lab} · ', 1)
        out.append(tag + body)
        last = end
    s = "".join(out) if secs else s
    missing = set(re.findall(r"\{\{([a-z0-9]+)\}\}", s)) - set(num)
    if missing: raise SystemExit(f"unknown section refs: {missing}")
    s = re.sub(r"\{\{([a-z0-9]+)\}\}", lambda m: f'<a href="#{m.group(1)}">{num[m.group(1)]}</a>', s)
    # TOC grouped by part
    titles = {sid: re.search(r'id="%s"[^>]*>.*?<span class="sec-n">[^·]*· ([^<]*)</span>' % sid, s, re.S).group(1) for sid, _, _ in order}
    groups, toc = [], []
    for sid, part, app in order:
        if not groups or groups[-1][0] != part: groups.append((part, []))
        groups[-1][1].append(f'<a href="#{sid}">{num[sid]} {titles[sid]}</a>')
    for part, items in groups:
        toc.append(f'<li><b>{part}</b> ' + " · ".join(items) + "</li>")
    s = s.replace('<ul class="toc" id="toc"></ul>', '<ul class="toc paper" id="toc">' + "".join(toc) + "</ul>")
    return s


def stock_result(R):
    """Card result of the stock DP-HLS 256 bp builds (S1 preferred), or None."""
    # 147312 (S1) built PE64 NB4 NK6 (not NB8 NK4); S2 (PE128) failed placement
    for b in ("la_stock_pe64_nb4_nk6_L256", "la_stock_pe64_nb8_nk4_L256", "la_stock_pe128_nb4_nk4_L256"):
        for f in sorted(glob.glob(os.path.join(R, f"results/card/{b}*/**/tput*.json"), recursive=True)):
            try: j = json.load(open(f))
            except Exception: continue
            g = j.get("gcups_kernel") or j.get("gcups")
            if g: return dict(build=b, gcups=float(g), mhz=j.get("mhz") or j.get("clock_mhz"), path=os.path.relpath(f, R))
    return None


def esc(t): return t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def journey(R):
    h = json.load(open(os.path.join(R, "reports/data/history.json")))["metrics_timeline"]
    d0, d1 = date(2026, 11, 14), date(2026, 12, 12)
    X0, X1, Y0, Y1, GMAX = 60, 880, 300, 20, 1600
    x = lambda d: X0 + (X1 - X0) * (date.fromisoformat(d) - d0).days / (d1 - d0).days
    y = lambda g: Y0 - (Y0 - Y1) * g / GMAX
    o = []
    for g in range(0, GMAX + 1, 400):
        o.append(f'<line x1="{X0}" x2="{X1}" y1="{y(g):.1f}" y2="{y(g):.1f}" stroke="var(--rule)"/>'
                 f'<text x="{X0-8}" y="{y(g)+4:.1f}" text-anchor="end" font-size="12" class="s">{g:,}</text>')
    o.append(f'<line x1="{X0}" x2="{X1}" y1="{y(1500):.1f}" y2="{y(1500):.1f}" stroke="var(--or)" stroke-dasharray="6 4"/>'
             f'<text x="{X1}" y="{y(1500)-6:.1f}" text-anchor="end" font-size="12" fill="var(--or)">goal 1.5 TCUPS</text>')
    for dd in ("2026-11-16", "2026-11-20", "2026-11-24", "2026-11-28", "2026-12-02", "2026-12-06", "2026-12-10"):
        o.append(f'<text x="{x(dd):.1f}" y="{Y0+18}" text-anchor="middle" font-size="12" class="s">{dd[5:].replace("-", "/")}</text>')
    best, pts = 0, []
    for e in h:
        g = e["gcups"]; isbest = g > best; best = max(best, g)
        pts.append((e, isbest))
    path = [(x(e["date"]), y(e["gcups"])) for e, b in pts if b]
    o.append('<polyline fill="none" stroke="var(--or)" stroke-width="1.5" points="' + " ".join(f"{a:.1f},{b:.1f}" for a, b in path) + '"/>')
    lab = {"swg_short": None, "short3cs_a": "523 C-slow", "v4_qr_chip": "944.6 first 16-engine chip", "v4_qc": "1,043.8 credit FIFO",
           "L3f_rl_full": "1,162.9 3-bit store", "F3b_wk_card": "1,202.8 wk", "M10_mx_card": "882.8 20 engines",
           "M6_hbmc": "659.5 shared HBM"}
    seen = set()
    for e, b in pts:
        cx, cy = x(e["date"]), y(e["gcups"])
        o.append(f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="5" fill="{"var(--or)" if b else "var(--bg)"}" stroke="{"var(--or)" if b else "var(--soft)"}" stroke-width="1.5"><title>{esc(e["label"])}: {e["gcups"]:,} GCUPS</title></circle>')
        t = lab.get(e["id"])
        if e["id"] == "swg_short":
            t = "374 DP-HLS fork" if e["gcups"] > 350 else None
        if t and e["id"] + t not in seen:
            seen.add(e["id"] + t)
            anchor, dx = ("end", -9) if e["id"] in ("F3b_wk_card", "L3f_rl_full") else ("start", 9)
            if e["id"] == "v4_qc": dx = 12
            dy = 18 if e["id"] in ("M10_mx_card", "M6_hbmc", "v4_qr_chip", "v4_qc") else -10
            o.append(f'<text x="{cx+dx:.1f}" y="{cy+dy:.1f}" text-anchor="{anchor}" font-size="12">{esc(t)}</text>')
    return "".join(o)


def cmpbars(R, s1):
    rows = [("Stock DP-HLS LA, 2,048 bp (U50)", 6.73, "g"), ("DP-HLS LA 256 bp, published (sim.)", 178, "g")]
    if s1: rows.insert(1, ("Stock DP-HLS LA, 256 bp (U50)", s1["gcups"], "g"))
    rows += [("swg_short, DP-HLS fork", 374.0, "k"), ("short3cs_a, C-slow", 523.0, "k"), ("v4_qr, 16 engines", 944.6, "k"),
             ("v4_rl, 3-bit store", 1162.9, "k"), ("swg_v4_wk, this work", 1202.8, "o")]
    X0, X1, top, rh = 210, 470, 14, 34
    xv = lambda v: X0 + (X1 - X0) * math.log10(v) / math.log10(2000)
    o = []
    for v in (1, 10, 100, 1000):
        o.append(f'<line x1="{xv(v):.1f}" x2="{xv(v):.1f}" y1="{top-4}" y2="{top+rh*len(rows)}" stroke="var(--rule)"/>'
                 f'<text x="{xv(v):.1f}" y="{top+rh*len(rows)+14}" text-anchor="middle" font-size="11" class="s">{v:,}</text>')
    for i, (t, v, c) in enumerate(rows):
        yy = top + i * rh
        fill = {"g": "var(--rule)", "k": "var(--ink)", "o": "var(--or)"}[c]
        o.append(f'<text x="{X0-8}" y="{yy+17}" text-anchor="end" font-size="12">{esc(t)}</text>'
                 f'<rect x="{X0}" y="{yy+5}" width="{xv(v)-X0:.1f}" height="18" fill="{fill}" rx="2"/>'
                 f'<text x="{xv(v)+6:.1f}" y="{yy+18}" font-size="12" class="mono">{v:,.1f}</text>')
    return "".join(o)


def timeline():
    X0, W, T = 120, 500, 2600
    sx = lambda c: X0 + W * c / T
    o = ['<text x="10" y="22" font-weight="600" font-size="13">DP-HLS block, 64 PEs</text>']
    ph = [("copy in", 0, 256, "var(--rule)"), ("strip 1", 256, 319, "var(--ink)"), ("2", 575, 319, "var(--ink)"),
          ("3", 894, 319, "var(--ink)"), ("4", 1213, 319, "var(--ink)"), ("traceback ≤512", 1532, 512, "var(--s0)"),
          ("copy out 512", 2044, 512, "var(--rule)")]
    for t, a, d, c in ph:
        txt = "var(--bg)" if c in ("var(--ink)", "var(--s0)") else "var(--ink)"
        o.append(f'<rect x="{sx(a):.1f}" y="34" width="{sx(a+d)-sx(a)-1:.1f}" height="30" fill="{c}"/>'
                 f'<text x="{(sx(a)+sx(a+d))/2:.1f}" y="54" text-anchor="middle" font-size="11" style="fill:{txt}">{t}</text>')
    o.append(f'<text x="{X0-8}" y="54" text-anchor="end" font-size="11" class="s">1 pair</text>')
    o.append(f'<text x="10" y="92" font-size="12" class="s">fill computes on 1,276 of ≈2,556 clocks; 65,536 cells / (64 PEs × 2,556) = 0.40 cells per PE-clock</text>')
    o.append('<text x="10" y="132" font-weight="600" font-size="13">swg_v4 engine, 256 PEs</text>')
    for r, (lab, off) in enumerate((("fill, stream 0", 0), ("fill, stream 1", 1))):
        yy = 146 + r * 36
        o.append(f'<text x="{X0-8}" y="{yy+20}" text-anchor="end" font-size="11" class="s">{lab}</text>')
        for k in range(5):
            a = k * 512
            col = "var(--s0)" if off == 0 else "var(--s1)"
            o.append(f'<rect x="{sx(a):.1f}" y="{yy}" width="{sx(a+512)-sx(a)-1:.1f}" height="28" fill="{col}"/>'
                     f'<text x="{(sx(a)+sx(a+512))/2:.1f}" y="{yy+18}" text-anchor="middle" font-size="11" style="fill:var(--bg)">pair {2*k+off}</text>')
    yy = 222
    o.append(f'<text x="{X0-8}" y="{yy+20}" text-anchor="end" font-size="11" class="s">walkers</text>')
    for k in range(4):
        a = 1024 + k * 512 - 512
        if a + 512 > T: break
        o.append(f'<rect x="{sx(a):.1f}" y="{yy}" width="{sx(min(a+460, T))-sx(a):.1f}" height="28" fill="var(--orf)" stroke="var(--or)"/>'
                 f'<text x="{(sx(a)+sx(min(a+460, T)))/2:.1f}" y="{yy+18}" text-anchor="middle" font-size="11">tb pairs {2*k},{2*k+1}</text>')
    o.append('<text x="10" y="276" font-size="12" class="s">2 pairs per 512 clocks, traceback concurrent: 0.979 cells per PE-clock measured</text>')
    for c in range(0, T + 1, 512):
        o.append(f'<line x1="{sx(c):.1f}" x2="{sx(c):.1f}" y1="292" y2="298" stroke="var(--soft)"/>'
                 f'<text x="{sx(c):.1f}" y="312" text-anchor="middle" font-size="11" class="s">{c:,}</text>')
    o.append(f'<text x="{X0+W}" y="326" text-anchor="end" font-size="11" class="s">clocks</text>')
    return "".join(o)


def hostseq():
    tin, tk, tout = 9.9, 10.9, 9.8  # ms; copies split by bytes (105.2 MB in, 103.2 MB out) over 19.7 ms
    Y0, H, T = 40, 440, tin + tk + tout
    sy = lambda t: Y0 + H * t / T
    lanes = [("host thread", 70), ("PCIe DMA", 160), ("CU 1", 240), ("CU 2", 310), ("CU 3", 380), ("CU 4", 450)]
    o = []
    for t, xx in lanes:
        o.append(f'<text x="{xx}" y="24" text-anchor="middle" font-size="12" font-weight="600">{t}</text>'
                 f'<line x1="{xx}" x2="{xx}" y1="{Y0}" y2="{Y0+H}" stroke="var(--rule)"/>')
    o.append(f'<rect x="130" y="{sy(0):.1f}" width="60" height="{sy(tin)-sy(0):.1f}" fill="var(--rule)"/>'
             f'<text x="160" y="{(sy(0)+sy(tin))/2:.1f}" text-anchor="middle" font-size="11">sync in</text>'
             f'<text x="160" y="{(sy(0)+sy(tin))/2+14:.1f}" text-anchor="middle" font-size="10" class="s">105 MB</text>')
    o.append(f'<rect x="130" y="{sy(tin+tk):.1f}" width="60" height="{sy(T)-sy(tin+tk):.1f}" fill="var(--rule)"/>'
             f'<text x="160" y="{(sy(tin+tk)+sy(T))/2:.1f}" text-anchor="middle" font-size="11">sync out</text>'
             f'<text x="160" y="{(sy(tin+tk)+sy(T))/2+14:.1f}" text-anchor="middle" font-size="10" class="s">103 MB</text>')
    for _, xx in lanes[2:]:
        for c in range(4):
            a = tin + c * tk / 4
            o.append(f'<rect x="{xx-26}" y="{sy(a):.1f}" width="52" height="{sy(a+tk/4)-sy(a)-1.5:.1f}" fill="{"var(--or)" if c % 2 == 0 else "var(--orf)"}" stroke="var(--or)"/>'
                     f'<text x="{xx}" y="{(sy(a)+sy(a+tk/4))/2+4:.1f}" text-anchor="middle" font-size="10" style="fill:{"var(--bg)" if c % 2 == 0 else "var(--ink)"}">call {c+1}</text>')
    o.append(f'<path d="M70 {sy(tin):.1f} H212" stroke="var(--ink)" marker-end="url(#ah)"/>'
             f'<text x="74" y="{sy(tin)-6:.1f}" font-size="10">start × 16</text>')
    for c in range(1, 5):
        t = tin + c * tk / 4
        o.append(f'<circle cx="70" cy="{sy(t):.1f}" r="3" fill="var(--ink)"/>')
    o.append(f'<text x="76" y="{sy(tin+tk/2):.1f}" font-size="10" class="s">poll</text><text x="76" y="{sy(tin+tk/2)+12:.1f}" font-size="10" class="s">state()</text>')
    o.append('<defs><marker id="ah" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0L8 4L0 8z" fill="var(--ink)"/></marker></defs>')
    for t, lab in ((0, "0"), (tin, f"{tin} ms"), (tin + tk, f"{tin+tk:.1f} ms"), (T, f"{T:.1f} ms")):
        o.append(f'<text x="552" y="{sy(t)+4:.1f}" text-anchor="end" font-size="10" class="s">{lab}</text>')
    o.append(f'<path d="M20 {sy(tin):.1f} V{sy(tin+tk):.1f}" stroke="var(--or)" stroke-width="3"/>'
             f'<text x="16" y="{(sy(tin)+sy(tin+tk))/2:.1f}" font-size="11" fill="var(--or)" transform="rotate(-90 16 {(sy(tin)+sy(tin+tk))/2:.1f})" text-anchor="middle">kernel-only 10.9 ms</text>')
    o.append(f'<path d="M40 {sy(0):.1f} V{sy(T):.1f}" stroke="var(--soft)" stroke-width="1.5" stroke-dasharray="4 3"/>'
             f'<text x="36" y="{(sy(0)+sy(tin))/2:.1f}" font-size="11" class="s" transform="rotate(-90 36 {(sy(0)+sy(tin))/2:.1f})" text-anchor="middle">end-to-end 30.6 ms</text>')
    return "".join(o)


def figs(R, s):
    s1 = stock_result(R)
    s = s.replace("__JOURNEY__", journey(R)).replace("__CMPBARS__", cmpbars(R, s1))
    s = s.replace("__TIMELINE__", timeline()).replace("__HOSTSEQ__", hostseq())
    if s1:
        s = s.replace("__S1__", f"{s1['gcups']:,.1f}").replace("__S1SRC__", f"card, {s1['build']}").replace("__S1MHZ__", str(s1["mhz"] or "—"))
    else:
        s = s.replace("__S1__", "pending").replace("__S1SRC__", "building (S1/S2), card run to follow").replace("__S1MHZ__", "—")
    return s
