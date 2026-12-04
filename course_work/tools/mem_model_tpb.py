#!/usr/bin/env python3
"""Traceback-memory / block / cycle model for DP-HLS *banded* global two-piece affine (notes/banded_tp/RESULTS.md).

Fixed banding (DP-HLS include/dp_hls_common.h, BANDING FIXED):
    TB_CHUNK_WIDTH = 2*BW + 2*PE - 2,   TBMEM_SIZE = (L/PE) * TB_CHUNK_WIDTH   words (one word = one wavefront of a chunk)
Layouts (7-bit two-piece pointer):
    perpe : PE banks of 7 b x depth (stock DP-HLS, BRAM)            -> RAMB36 per bank from the best BRAM18 tiling
    bin   : one word of 7*PE bits                                    -> URAM = ceil(W/72) * ceil(depth/4096)
    sep   : 7*ceil(PE/3) (radix-5 dir groups) + 8*ceil(2*PE/5) (r3 trit bytes) bits (dphls_tp TP_SEP)
U50: 640 URAM (320 per SLR), 1344 RAMB36 (kernel-usable ~1163 measured for stock GL), 870,720 CLB LUT.
Band (row r, 0-based cell (r, j)): j in [r - BW, r + BW - 1] (2*BW cells per row, clipped to [0, R)).
Wavefront cycles per chunk ck: from max(ck*PE - BW, 0) to min(ck*PE + BW + PE - 2, R - 1) + lql - 1.
Usage: mem_model_tpb.py [--pe 128] [--json out.json]
"""
import argparse
import json
import math

BRAM18 = [(16384, 1), (8192, 2), (4096, 4), (2048, 9), (1024, 18), (512, 36)]
URAM_TOTAL, URAM_SLR, RAMB36_AVAIL, LUT_TOTAL = 640, 320, 1163, 870720


def depth(pe, L, bw):
    if bw is None:  # unbanded (rectangular)
        return (L // pe) * (L + pe - 1)
    return (L // pe) * (2 * bw + 2 * pe - 2)


def width(scheme, pe):
    return {"perpe": 7, "bin": 7 * pe, "sep": 7 * math.ceil(pe / 3) + 8 * math.ceil(2 * pe / 5)}[scheme]


def uram(scheme, pe, L, bw):
    return math.ceil(width(scheme, pe) / 72) * math.ceil(depth(pe, L, bw) / 4096)


def perpe_ramb36(pe, L, bw):
    d = depth(pe, L, bw)
    n18 = min(math.ceil(d / sd) * math.ceil(7 / sw) for sd, sw in BRAM18)
    return pe * n18 / 2


def fill_cycles(pe, Q, R, bw):
    tot = 0
    for ck in range((Q + pe - 1) // pe):
        lql = min(pe, Q - ck * pe)
        if bw is None:
            tot += R + lql - 1
        else:
            s = max(ck * pe - bw, 0)
            e = min(ck * pe + bw + pe - 2, R - 1)
            tot += e + lql - s
    return tot


def band_cells(Q, R, bw):
    if bw is None:
        return Q * R
    return sum(max(0, min(R, r + bw) - max(0, r - bw)) for r in range(Q))


def blocks_by_uram(u):
    # blocks are split across the two SLRs: floor(320/u) per SLR
    return 2 * (URAM_SLR // u) if u else 99


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pe", type=int, default=128)
    ap.add_argument("--json")
    ap.add_argument("--lut-bin", type=float, default=64.0e3, help="LUT per bin block (unbanded chip build: 255.9k/4)")
    ap.add_argument("--lut-sep", type=float, default=67.5e3, help="LUT per sep block (337.4k/5)")
    ap.add_argument("--lut-budget", type=float, default=520e3, help="kernel LUT that still routes at a usable clock")
    ap.add_argument("--overhead-per-L", type=float, default=17.5e3 / 2048,
                    help="non-fill, non-TB cycles per unit L (unbanded measured 54.7k - 34.8k fill - 2.4k TB at L2048)")
    a = ap.parse_args()
    pe = a.pe
    rows = []
    for L in (2048, 4096, 8192):
        for bw in (64, 128, 256, 500, 1000, 2000, None):
            if bw is not None and bw >= L:
                continue
            r = dict(L=L, bw=bw if bw else "unbanded", depth=depth(pe, L, bw), cells_band=band_cells(L, L, bw),
                     cells_full=L * L, fill=fill_cycles(pe, L, L, bw))
            for s in ("bin", "sep"):
                r["uram_" + s] = uram(s, pe, L, bw)
                r["blk_uram_" + s] = blocks_by_uram(r["uram_" + s])
                r["blk_lut_" + s] = int(a.lut_budget // getattr(a, "lut_" + s))
                r["blk_" + s] = min(r["blk_uram_" + s], r["blk_lut_" + s], 10)
                r["bind_" + s] = "URAM" if r["blk_uram_" + s] < min(r["blk_lut_" + s], 10) else "LUT"
            r["ramb36_perpe"] = perpe_ramb36(pe, L, bw)
            r["blk_perpe"] = int(RAMB36_AVAIL // (r["ramb36_perpe"] + 31))
            tb = 1.16 * L
            r["cycles_est"] = r["fill"] + tb + a.overhead_per_L * L
            r["fill_frac"] = r["fill"] / r["cycles_est"]
            r["sep_vs_bin_blocks"] = r["blk_sep"] / r["blk_bin"] if r["blk_bin"] else float("inf")
            rows.append(r)
    hdr = ("L", "bw", "depth", "uram_bin", "uram_sep", "blk_uram_bin", "blk_uram_sep", "blk_bin", "blk_sep", "bind_bin",
           "bind_sep", "sep_vs_bin_blocks", "ramb36_perpe", "blk_perpe", "fill", "cycles_est", "fill_frac", "cells_band")
    print(" | ".join(hdr))
    for r in rows:
        print(" | ".join(f"{r[k]:.2f}" if isinstance(r[k], float) else str(r[k]) for k in hdr))
    if a.json:
        json.dump(rows, open(a.json, "w"), indent=1)


if __name__ == "__main__":
    main()
