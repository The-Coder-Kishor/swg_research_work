#!/usr/bin/env python3
"""Traceback-memory model for DP-HLS global linear (per alignment block).

Depth formula (DP-HLS include/dp_hls_common.h, rectangular banding):
    TBMEM_SIZE = (MAXQ / PE) * (MAXR + PE - 1)       [words; one word = one wavefront of one chunk]
Schemes:
    perpe : PE banks, each 2 bits x TBMEM_SIZE        (DP-HLS default, cyclic partition)
    bin   : 1 bank, 2*PE bits x TBMEM_SIZE            (binary-merged)
    r3    : 1 bank, 8*ceil(PE/5) bits x TBMEM_SIZE    (radix-3-merged, 5 trits per byte)
Primitive aspect ratios (UltraScale+): RAMB36E2 32Kx1 16Kx2 8Kx4 4Kx9 2Kx18 1Kx36 512x72(SDP);
RAMB18E2 16Kx1 8Kx2 4Kx4 2Kx9 1Kx18 512x36(SDP); URAM288 4Kx72; LUTRAM 64x1 per LUT (single-port).
Costs are reported in BRAM36 equivalents (BRAM18 = 0.5), URAM blocks, and LUTs.

Usage: mem_model.py --pe 64 --len 256 [--json]     |   mem_model.py --sweep   (CSV over PE x len)
"""
import argparse
import json
import math

BRAM36 = [(32768, 1), (16384, 2), (8192, 4), (4096, 9), (2048, 18), (1024, 36), (512, 72)]
BRAM18 = [(16384, 1), (8192, 2), (4096, 4), (2048, 9), (1024, 18), (512, 36)]
URAM = [(4096, 72)]


def depth(pe, maxq, maxr):
    assert maxq % pe == 0, "MAX_QUERY_LENGTH must be a multiple of PE_NUM (DP-HLS static_assert)"
    return (maxq // pe) * (maxr + pe - 1)


def width(scheme, pe):
    return {"perpe": 2, "bin": 2 * pe, "r3": 8 * math.ceil(pe / 5)}[scheme]


def banks(scheme, pe):
    return pe if scheme == "perpe" else 1


def tile(d, w, shapes):
    return min(((math.ceil(d / sd) * math.ceil(w / sw), (sd, sw)) for sd, sw in shapes), key=lambda x: x[0])


def model(scheme, pe, maxq, maxr):
    D, W, B = depth(pe, maxq, maxr), width(scheme, pe), banks(scheme, pe)
    n36, a36 = tile(D, W, BRAM36)
    n18, a18 = tile(D, W, BRAM18)
    nU, aU = tile(D, W, URAM)
    lut = math.ceil(D / 64) * W  # single-port distributed RAM, 64x1 per LUT (+ read mux not counted)
    bram_eq = min(n36, n18 * 0.5)  # BRAM36 equivalents per bank
    bits_stored = pe * (maxr + pe - 1) * (maxq // pe) * (2 if scheme != "r3" else 1.6)
    out = dict(scheme=scheme, pe=pe, maxq=maxq, maxr=maxr, depth=D, word_bits=W, banks=B,
               bram36_per_bank=n36, bram36_aspect=a36, bram18_per_bank=n18, bram18_aspect=a18,
               bram36_eq_total=B * bram_eq, uram_total=B * nU, lutram_luts_total=B * lut,
               payload_bits=int(bits_stored))
    out["fill_ratio_bram"] = out["payload_bits"] / (out["bram36_eq_total"] * 36864) if out["bram36_eq_total"] else 0
    out["cheapest"] = min([("bram", out["bram36_eq_total"] / 1344.0 * 2),  # normalize by U50 BRAM36 count (1344)
                           ("uram", out["uram_total"] / 640.0),
                           ("lutram", out["lutram_luts_total"] / 871680.0)], key=lambda x: x[1])[0]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pe", type=int, default=64)
    ap.add_argument("--len", type=int, default=256)
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--sweep", action="store_true")
    a = ap.parse_args()
    if a.sweep:
        keys = None
        for L in (240, 256, 260, 512, 1024, 2048):
            for pe in (8, 16, 32, 36, 40, 45, 48, 60, 64, 65, 72, 80, 90, 128):
                if L % pe:
                    continue
                for s in ("perpe", "bin", "r3"):
                    m = model(s, pe, L, L)
                    if keys is None:
                        keys = [k for k in m if k != "cheapest"]
                        print(",".join(keys))
                    print(",".join(str(m[k]).replace(",", ";") for k in keys))
        return
    rows = [model(s, a.pe, a.len, a.len) for s in ("perpe", "bin", "r3")]
    if a.json:
        print(json.dumps(rows, indent=1))
    else:
        for m in rows:
            print(f"{m['scheme']:6s} PE={m['pe']} L={m['maxq']} depth={m['depth']} word={m['word_bits']}b banks={m['banks']}"
                  f" BRAM36eq={m['bram36_eq_total']} (36:{m['bram36_aspect']}x{m['bram36_per_bank']}, 18:{m['bram18_aspect']}x{m['bram18_per_bank']})"
                  f" URAM={m['uram_total']} LUTRAM_LUTs={m['lutram_luts_total']} fill={m['fill_ratio_bram']:.2f}")


if __name__ == "__main__":
    main()
