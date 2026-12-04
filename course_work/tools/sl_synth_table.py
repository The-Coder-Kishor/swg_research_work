#!/usr/bin/env python3
"""HLS (v++ -c) per-block summary for the local_linear END-free study (builds/sl_*; NB=1 so AlignStatic = one block).

Columns: AlignStatic totals (BRAM18 / URAM / LUT / FF / DSP), est. clock of AlignStatic, the wavefront loop and the
traceback loop; II of both loops; per-instance LUT/FF of ChunkCompute (fill), TracebackFixedSize, the ReductionMax
pipeline and AlignStatic's register/multiplexer rows (where ScorePack maxima and the origin registers land); every
memory (words x bits, BRAM18 / URAM).
Usage: tools/sl_synth_table.py [build-name-glob ...]   (default builds/sl_*)   -> markdown on stdout
"""
import glob
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(p):
    try:
        return open(p, errors="replace").read()
    except OSError:
        return ""


def rows(text, section):
    """Yield cell lists of the '|...|' table rows after the first line containing `section`."""
    i = text.find(section)
    if i < 0:
        return
    started = False
    for line in text[i:].splitlines()[1:]:
        s = line.strip()
        if s.startswith("|"):
            started = True
            yield [c.strip() for c in s.strip("|").split("|")]
        elif started and not s.startswith("+"):
            return


def clock(text):
    m = re.search(r"\|ap_clk\s*\|\s*[\d.]+ ns\|\s*([\d.]+) ns\|", text)
    return m.group(1) if m else ""


def loop_ii(text, name):
    for c in rows(text, "* Loop:"):
        if c and c[0].lstrip("- ").strip() == name:
            return c[4]
    return ""


def parse(d):
    h = os.path.join(d, "hls")
    al = read(os.path.join(h, "AlignStatic_csynth.rpt"))
    out = {"name": os.path.basename(d)}
    for c in rows(al, "== Utilization Estimates"):
        if c[0] == "Total":
            out.update(bram18=c[1], dsp=c[2], ff=c[3], lut=c[4], uram=c[5])
        if c[0] == "Register":
            out["reg_ff"] = c[3]
        if c[0] == "Multiplexer":
            out["mux_lut"] = c[4]
        if c[0] == "Total":
            break
    out["clk_align"] = clock(al)
    inst = {}
    ut = al[al.find("== Utilization Estimates"):]
    sec = ut[ut.find("+ Detail:"):]
    for c in rows(sec, "* Instance:"):
        if len(c) >= 7 and c[1]:
            inst[c[1]] = c
    def inst_of(prefix):
        for k, v in inst.items():
            if k.startswith(prefix):
                return v
        return None
    for key, pre in (("fill", "ChunkCompute"), ("tb", "TracebackFixedSize"), ("redmax", "AlignStatic_Pipeline_ReductionMax")):
        v = inst_of(pre)
        if v:
            out[key + "_lut"], out[key + "_ff"] = v[5], v[4]
    mems = []
    for c in rows(sec, "* Memory:"):
        if c[0].endswith("_U") and len(c) >= 8:
            mems.append(f"{c[0][:-2]}:{c[6]}x{c[7]} b18={c[2]} u={c[5]}")
    out["mems"] = "; ".join(mems)
    wf = glob.glob(os.path.join(h, "*Iterating_Wavefronts_csynth.rpt"))
    tb = glob.glob(os.path.join(h, "*TracebackLoop_csynth.rpt"))
    if wf:
        t = read(wf[0]); out["wf_ii"] = loop_ii(t, "Iterating_Wavefronts"); out["clk_wf"] = clock(t)
    if tb:
        t = read(tb[0]); out["tb_ii"] = loop_ii(t, "TracebackLoop"); out["clk_tb"] = clock(t)
    return out


COLS = ["name", "bram18", "uram", "lut", "ff", "dsp", "clk_align", "clk_wf", "clk_tb", "wf_ii", "tb_ii",
        "fill_lut", "fill_ff", "tb_lut", "tb_ff", "redmax_lut", "redmax_ff", "mux_lut", "reg_ff", "mems"]


def main():
    pats = sys.argv[1:] or ["sl_*"]
    ds = sorted({d for p in pats for d in glob.glob(os.path.join(REPO, "builds", p)) if os.path.isdir(os.path.join(d, "hls"))})
    print("| " + " | ".join(COLS) + " |")
    print("|" + "---|" * len(COLS))
    for d in ds:
        r = parse(d)
        print("| " + " | ".join(str(r.get(c, "")) for c in COLS) + " |")


if __name__ == "__main__":
    main()
