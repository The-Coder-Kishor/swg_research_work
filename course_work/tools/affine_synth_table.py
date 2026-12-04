#!/usr/bin/env python3
"""HLS (v++ -c) report table for the affine packing study: builds/ga_<scheme>_pe<PE>_nb<NB>_nk<NK>_L<L>[_tag]/hls.

Per build: top-level totals (BRAM18/DSP/FF/LUT/URAM, est. clock), the tbp_matrix binding (impl, BRAM18, URAM,
words x bits), the TracebackLoop and Iterating_Wavefronts pipelines (II, iteration latency, est. clock, LUT), and
the URAM model ceil(W/72) * ceil(depth/4096) for comparison (HLS URAM counts are not what Vivado places).
Usage: affine_synth_table.py [--md]
"""
import glob
import math
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME_RE = re.compile(r"ga_(?P<s>perpe|bin|r3)_pe(?P<pe>\d+)_nb(?P<nb>\d+)_nk(?P<nk>\d+)_L(?P<L>\d+)(?:_(?P<tag>.+))?$")


def read(p):
    try:
        return open(p, errors="replace").read()
    except OSError:
        return ""


def row(text, first):
    for l in text.splitlines():
        c = [x.strip() for x in l.strip().strip("|").split("|")]
        if c and c[0] == first:
            return c
    return None


def est_clock(text):
    m = re.search(r"\|ap_clk\s*\|\s*([\d.]+) ns\|\s*([\d.]+) ns\|", text)
    return float(m.group(2)) if m else None


def loop_info(text, name):
    for l in text.splitlines():
        if re.match(r"\s*\|- " + name + r"\b", l):
            c = [x.strip() for x in l.strip().strip("|").split("|")]
            return dict(iter_lat=c[3], ii=c[4])
    return {}


def model(scheme, pe, L):
    depth = (L // pe) * (L + pe - 1)
    if scheme == "bin":
        w = 4 * pe
    elif scheme == "r3":
        w = 8 * math.ceil(pe / 5) + 2 * pe
    else:
        return None, None, depth
    return w, math.ceil(w / 72) * math.ceil(depth / 4096), depth


def parse(d):
    m = NAME_RE.match(os.path.basename(d))
    if not m:
        return None
    s, pe, L = m["s"], int(m["pe"]), int(m["L"])
    h = os.path.join(d, "hls")
    top = read(os.path.join(h, "seq_align_multiple_static_csynth.rpt"))
    if not top:
        return None
    r = dict(name=os.path.basename(d), scheme=s, pe=pe, nb=int(m["nb"]), L=L, tag=m["tag"] or "")
    t = row(top, "Total")
    if t:
        r.update(bram18=t[1], dsp=t[2], ff=t[3], lut=t[4], uram=t[5])
    r["est_ns"] = est_clock(top)
    al = read(os.path.join(h, "AlignStatic_csynth.rpt"))
    tb = [[x.strip() for x in l.strip().strip("|").split("|")] for l in al.splitlines()
          if re.match(r"\s*\|tbp_matrix(_\d+)?_U", l)]
    if tb:
        r["tb_banks"] = len(tb)
        r["tb_impl"] = tb[0][1].split("_RAM_")[-1] if "_RAM_" in tb[0][1] else tb[0][1]
        r["tb_bram18"] = sum(int(c[2]) for c in tb)
        r["tb_uram"] = sum(int(c[5]) for c in tb)
        r["tb_words"], r["tb_bits"] = tb[0][6], tb[0][7]
    for key, pat, loop in (("tb", "*TracebackLoop_csynth.rpt", "TracebackLoop"),
                           ("wf", "*Iterating_Wavefronts_csynth.rpt", "Iterating_Wavefronts")):
        f = sorted(glob.glob(os.path.join(h, pat)))
        if f:
            x = read(f[0])
            r[key + "_ns"] = est_clock(x)
            r.update({key + "_" + k: v for k, v in loop_info(x, loop).items()})
            tt = row(x.split("Utilization Estimates")[-1], "Total")
            if tt:
                r[key + "_lut"] = tt[4]
    w, mu, depth = model(s, pe, L)
    r.update(model_bits=w, model_uram=mu, depth=depth)
    return r


def main():
    rows = [x for x in (parse(d) for d in sorted(glob.glob(os.path.join(REPO, "builds", "ga_*")))) if x]
    order = {"perpe": 0, "bin": 1, "r3": 2}
    rows.sort(key=lambda r: (r["L"] > 300, r["pe"], order[r["scheme"]], r["tag"]))
    hdr = ["build", "word b", "model URAM", "HLS tb_matrix", "HLS URAM/BRAM18 (top)", "LUT (top)", "est ns (top)",
           "TB loop II / lat / est ns / LUT", "WF loop II / est ns / LUT"]
    print("| " + " | ".join(hdr) + " |")
    print("|" + "---|" * len(hdr))
    for r in rows:
        tbm = f"{r.get('tb_impl', '?')} {r.get('tb_words', '?')}x{r.get('tb_bits', '?')}" \
              f" ({r.get('tb_banks', '?')} bank{'s' if r.get('tb_banks', 1) != 1 else ''}; U{r.get('tb_uram', '?')} B{r.get('tb_bram18', '?')})"
        print("| " + " | ".join(str(x) for x in [
            r["name"], r["model_bits"] or f"{4}x{r['pe']} banks", r["model_uram"] if r["model_uram"] is not None else "-",
            tbm, f"{r.get('uram', '?')}/{r.get('bram18', '?')}", r.get("lut", "?"), r.get("est_ns", "?"),
            f"{r.get('tb_ii', '?')} / {r.get('tb_iter_lat', '?')} / {r.get('tb_ns', '?')} / {r.get('tb_lut', '?')}",
            f"{r.get('wf_ii', '?')} / {r.get('wf_ns', '?')} / {r.get('wf_lut', '?')}"]) + " |")


if __name__ == "__main__":
    main()
