#!/usr/bin/env python3
"""Check tools/mem_model.py against post-route placement of the traceback memory.

Reads builds/<name>/impl/kernel_hier_util_routed.rpt (written by scripts/tcl/post_route.tcl) and extracts,
per AlignStatic block instance:
  - perpe: the sum of the `tbp_matrix*_U` instance rows (one per PE bank; Vivado keeps them as instances),
  - every build (method used for the results): per-block TB memory = AlignStatic per-block total - baseline, where
    baseline(PE, L) = per-primitive minimum of the AlignStatic per-block totals over the untagged perpe/bin/r3 builds
    at that PE/L. Each scheme puts its TB in one primitive class (perpe: LUTRAM; bin/r3: URAM or BRAM) and the
    non-TB buffers inside AlignStatic are identical across schemes, so the minimum is the non-TB part. This also
    covers PE >= 60, where the report is depth-truncated and the perpe tbp_matrix*_U rows are not listed.
  - perpe with listed tbp_matrix*_U rows: their sum is reported alongside as a cross-check (`perpe_bank_rows`).
Prints model vs measured per build; --json writes results/mem_check.json.
"""
import argparse
import glob
import json
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))
import mem_model  # noqa: E402

NAME_RE = re.compile(r"gl_(perpe|bin|r3)_pe(\d+)_nb(\d+)_nk(\d+)_L(\d+)(_.*)?$")
COLS = ("luts", "logic", "lutram", "srl", "ff", "ramb36", "ramb18", "uram", "dsp")


def rows(path):
    out = []
    for line in open(path, errors="replace"):
        c = [x.strip() for x in line.strip().strip("|").split("|")]
        if len(c) < 13 or c[0] in ("Instance", ""):
            continue
        try:
            vals = [float(x) for x in c[4:13]]
        except ValueError:
            continue
        out.append((c[0], dict(zip(COLS, vals))))
    return out


def measure(path):
    """Return (tb_banks_sum, alignstatic_total_sum, n_blocks) summed over all CUs/blocks."""
    banks = {k: 0.0 for k in COLS}
    selfr = {k: 0.0 for k in COLS}
    nblk = 0
    for inst, v in rows(path):
        if re.match(r"tbp_matrix(_\d+)?_U$", inst):
            for k in COLS:
                banks[k] += v[k]
        elif re.match(r"grp_AlignStatic_fu_\d+$", inst):
            nblk += 1
            for k in COLS:
                selfr[k] += v[k]
    return banks, selfr, nblk


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    meas = {}
    for d in sorted(glob.glob(os.path.join(REPO, "builds", "gl_*"))):
        f = os.path.join(d, "impl", "kernel_hier_util_routed.rpt")
        m = NAME_RE.match(os.path.basename(d))
        if not m or not os.path.exists(f) or (m.group(6) or "").startswith("_f") or not glob.glob(os.path.join(d, "*.xclbin")):
            continue  # completed builds only (post-route reports appear before the xclbin is written)
        meas[os.path.basename(d)] = (m.groups(), measure(f))
    base = {}
    for name, ((sch, pe, nb, nk, L, tag), (banks, selfr, nblk)) in meas.items():
        if (tag or "") not in ("", "_clkA") or not nblk:
            continue
        cur = {k: selfr[k] / nblk for k in COLS}
        key = (int(pe), int(L))
        if key in base:
            base[key] = ({k: min(base[key][0][k], cur[k]) for k in COLS}, base[key][1] | {sch})
        else:
            base[key] = (cur, {sch})
    res = []
    for name, ((sch, pe, nb, nk, L, tag), (banks, selfr, nblk)) in meas.items():
        pe, nb, nk, L = int(pe), int(nb), int(nk), int(L)
        model = mem_model.model(sch, pe, L, L)
        r = dict(build=name, scheme=sch, pe=pe, nb=nb, nk=nk, L=L, blocks=nblk,
                 model_depth=model["depth"], model_word_bits=model["word_bits"], model_uram=model["uram_total"],
                 model_bram36eq=model["bram36_eq_total"], model_lutram_luts=model["lutram_luts_total"])
        bl, schs = base.get((pe, L), (None, set()))
        if bl is not None and "perpe" in schs and len(schs) >= 2 and not (tag or "").startswith("_e7"):
            for k in ("lutram", "ramb36", "ramb18", "uram"):
                r[f"meas_{k}"] = selfr[k] - bl[k] * nblk
            r["method"] = "AlignStatic - baseline(min over " + "/".join(sorted(schs)) + f" at PE{pe} L{L})"
        else:
            for k in ("lutram", "ramb36", "ramb18", "uram"):
                r[f"meas_{k}"] = selfr[k]
            r["method"] = "AlignStatic total (no baseline trio; includes non-TB buffers)"
        if sch == "perpe" and banks["lutram"] + banks["ramb36"] + banks["ramb18"] + banks["uram"] > 0:
            r["perpe_bank_rows"] = {k: banks[k] / max(nblk, 1) for k in ("lutram", "ramb36", "ramb18", "uram")}
        per = max(nblk, 1)
        r["meas_kb"] = (288 * r["meas_uram"] + 36 * r["meas_ramb36"] + 18 * r["meas_ramb18"] + r["meas_lutram"] * 64 / 1024) / per
        prim = max((("uram", 288 * r["meas_uram"]), ("bram", 36 * r["meas_ramb36"] + 18 * r["meas_ramb18"]),
                    ("lutram", r["meas_lutram"] * 64 / 1024)), key=lambda x: x[1])[0]
        r["meas_primitive"] = prim
        r["model_kb_same_primitive"] = {"uram": 288 * model["uram_total"], "bram": 36 * model["bram36_eq_total"],
                                        "lutram": model["lutram_luts_total"] * 64 / 1024}[prim]
        r["payload_kb"] = model["payload_bits"] / 1024
        r["meas_per_block"] = {k: r[f"meas_{k}"] / per for k in ("lutram", "ramb36", "ramb18", "uram")}
        res.append(r)
    for r in res:
        p = r["meas_per_block"]
        print(f"{r['build']:40s} {r['meas_primitive']:6s} meas {r['meas_kb']:7.1f} Kb  model {r['model_kb_same_primitive']:7.1f} Kb  payload {r['payload_kb']:6.1f} Kb | model: URAM={r['model_uram']:<3} BRAM36eq={r['model_bram36eq']:<5} LUTRAM={r['model_lutram_luts']:<5} | "
              f"post-route/block: URAM={p['uram']:g} RAMB36={p['ramb36']:g} RAMB18={p['ramb18']:g} LUTRAM={p['lutram']:g}  [{r['method']}]"
              + (f" banks={r['perpe_bank_rows']}" if "perpe_bank_rows" in r else ""))
    if a.json:
        with open(os.path.join(REPO, "results", "mem_check.json"), "w") as f:
            json.dump(res, f, indent=1)


if __name__ == "__main__":
    main()
