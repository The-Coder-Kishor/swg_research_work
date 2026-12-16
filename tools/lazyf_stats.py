#!/usr/bin/env python3
"""Lazy-F (speculate the vertical gap never wins) trigger rate on swg_ref gen sets, scoring 2 -3 -2 -1.
Usage: lazyf_stats.py pairs.txt ...  (pairs from tools/swg_ref.py gen). Rows = query, groups of k rows per column."""
import sys, numpy as np
from numba import njit
M_, X_, O_, E_ = 2, -3, -2, -1
NINF = -10**6
@njit(cache=True)
def stats(q, r, ks):
    Lq, Lr = len(q), len(r)
    H = np.zeros((Lq+1, Lr+1), np.int64); I = np.full((Lq+1, Lr+1), NINF, np.int64); D = np.full((Lq+1, Lr+1), NINF, np.int64)
    for i in range(Lq+1): D[i,0] = 0      # column -1: D 0
    for j in range(Lr+1): I[0,j] = 0      # row -1: I 0
    win = np.zeros((Lq, Lr), np.uint8); up = np.zeros((Lq, Lr), np.uint8); zero = 0; ndiag=0; nleft=0
    for i in range(1, Lq+1):
        for j in range(1, Lr+1):
            io = H[i,j-1]+O_+E_; ie = I[i,j-1]+E_; I[i,j] = io if io > ie else ie
            do = H[i-1,j]+O_+E_; de = D[i-1,j]+E_; D[i,j] = do if do > de else de
            m = H[i-1,j-1] + (M_ if q[i-1]==r[j-1] else X_)
            a = I[i,j] if I[i,j] > D[i,j] else D[i,j]
            h = a if a > m else m
            if h < 0: h = 0
            H[i,j] = h
            nod = max(m, I[i,j], 0)
            if D[i,j] > nod: win[i-1,j-1] = 1
            if h == D[i,j] and h != I[i,j]: up[i-1,j-1] = 1
            elif h == I[i,j]: nleft += 1
            else: ndiag += 1
            if h == 0: zero += 1
    out = np.zeros((len(ks), 2), np.int64)
    for t in range(len(ks)):
        k = ks[t]; ng = 0; nf = 0
        for g in range(0, Lq, k):
            for j in range(Lr):
                ng += 1
                for i in range(g, min(g+k, Lq)):
                    if win[i,j] or up[i,j]:
                        nf += 1; break
        out[t,0] = ng; out[t,1] = nf
    return out, win.sum(), up.sum(), zero, Lq*Lr
ks = np.array([1,2,4,8,16,32,256])
for f in sys.argv[1:]:
    tot = np.zeros((len(ks),2), np.int64); W=U=Z=C=0
    for line in open(f):
        a = line.split()
        q = np.frombuffer(a[0].encode(), np.uint8); r = np.frombuffer(a[1].encode(), np.uint8)
        o, w, u, z, c = stats(q, r, ks); tot += o; W+=w; U+=u; Z+=z; C+=c
    print(f"{f.split('/')[-1]:9s} cells {C}: D strictly wins {W/C:.4%}, UP pointer {U/C:.4%}, H==0 {Z/C:.1%}")
    print("   k rows/group -> groups needing correction: " + "  ".join(f"k={k}:{tot[t,1]/tot[t,0]:.3%}" for t,k in enumerate(ks)))
