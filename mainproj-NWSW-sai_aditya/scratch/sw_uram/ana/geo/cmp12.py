"""Compare two routed builds (geo extraction dirs): per-array slack, footprint, location, region fill.
Usage: python -I cmp12.py <dir120> <dir136>
"""
import gzip, re, sys, statistics as st
from collections import defaultdict, Counter


def load(d):
    site = {}
    for ln in gzip.open(d + '/sites.txt.gz', 'rt'):
        p = ln.split()
        if len(p) >= 5:
            site[p[0]] = (p[1], int(p[2]), int(p[3]), p[4])
    used = set()
    usl = defaultdict(set)
    umem = defaultdict(Counter)
    for ln in gzip.open(d + '/cells.txt.gz', 'rt'):
        p = ln.split()
        if len(p) < 4:
            continue
        l = p[3].split('/')[0]
        used.add(l)
        if l in site:
            t = site[l][0]
            if t.startswith('SLICE'):
                usl[int(p[0])].add(l)
            elif t.startswith('URAM'):
                umem[int(p[0])]['U'] += 1
        if p[2].startswith('RAMB'):
            umem[int(p[0])]['B'] += 1
    for fn in ('kforeign.txt', 'sforeign.txt'):
        for ln in open(d + '/' + fn):
            used.add(ln.split()[0].split('/')[0])
    worst = {}
    nneg = Counter()
    import os
    pf = d + '/paths.txt.gz'
    for ln in (gzip.open(pf, 'rt') if os.path.exists(pf) else []):
        p = ln.split()
        s = float(p[0])
        m = re.search(r'units\[(\d+)\]', p[7]) or re.search(r'units\[(\d+)\]', p[6])
        if not m:
            continue
        u = int(m.group(1))
        if s < 0:
            nneg[u] += 1
        if u not in worst or s < worst[u]:
            worst[u] = s
    # region fill
    crt = Counter(); cru = Counter()
    for s, (t, x, y, cr) in site.items():
        if t.startswith('SLICE'):
            crt[cr] += 1
            if s in used:
                cru[cr] += 1
    fill = {cr: cru[cr] / crt[cr] for cr in crt}
    A = {}
    for u, ss in usl.items():
        xs = [site[s][1] for s in ss]; ys = [site[s][2] for s in ss]
        crs = Counter(site[s][3] for s in ss)
        cr = crs.most_common(1)[0][0]
        A[u] = dict(n=len(ss), w=max(xs) - min(xs), h=max(ys) - min(ys), cr=cr,
                    slr=int(re.search(r'Y(\d+)', cr).group(1)) // 4, ncr=len(crs),
                    fill=fill[cr], ws=worst.get(u, 0.1), neg=nneg[u], mem='B' if umem[u]['B'] else 'U')
    return A, fill


def med(v):
    return st.median(v) if v else float('nan')


A1, F1 = load(sys.argv[1])
A2, F2 = load(sys.argv[2])
for name, A in (('120', A1), ('136', A2)):
    ws = [a['ws'] for a in A.values()]
    print(f"\n== {name}: arrays {len(A)}  worst-slack median {med(ws):+.3f}  p10 {sorted(ws)[len(ws)//10]:+.3f}  min {min(ws):+.3f}  arrays failing {sum(1 for w in ws if w < 0)}")
    print(f"   slices/array median {med([a['n'] for a in A.values()]):.0f}  bbox w x h median {med([a['w'] for a in A.values()]):.0f} x {med([a['h'] for a in A.values()]):.0f}  clock regions/array median {med([a['ncr'] for a in A.values()]):.0f}")
    for s in (0, 1):
        us = [a for a in A.values() if a['slr'] == s]
        print(f"   SLR{s}: {len(us)} arrays (BRAM {sum(1 for a in us if a['mem']=='B')}), worst-slack median {med([a['ws'] for a in us]):+.3f}, slices median {med([a['n'] for a in us]):.0f}, bbox {med([a['w'] for a in us]):.0f}x{med([a['h'] for a in us]):.0f}")
    # slack vs fill of the array's main region
    bins = [(0, 0.9), (0.9, 0.95), (0.95, 0.98), (0.98, 1.01)]
    print('   by fill of main clock region: ' + '  '.join(f"{lo:.2f}-{hi:.2f}: n={len(v)} ws={med(v):+.3f}" for lo, hi in bins for v in [[a['ws'] for a in A.values() if lo <= a['fill'] < hi]]))
    # slack vs footprint
    ns = sorted(A.values(), key=lambda a: a['n'])
    q = len(ns) // 4
    print('   by slices/array quartile: ' + '  '.join(f"Q{i+1} n~{med([a['n'] for a in ns[i*q:(i+1)*q]]):.0f} ws={med([a['ws'] for a in ns[i*q:(i+1)*q]]):+.3f}" for i in range(4)))
    hs = sorted(A.values(), key=lambda a: a['h'] + a['w'])
    print('   by bbox (w+h) quartile: ' + '  '.join(f"Q{i+1} {med([a['w']+a['h'] for a in hs[i*q:(i+1)*q]]):.0f} ws={med([a['ws'] for a in hs[i*q:(i+1)*q]]):+.3f}" for i in range(4)))
    b = [a for a in A.values() if a['mem'] == 'B']
    if b:
        print(f"   BRAM arrays: n={len(b)} worst-slack median {med([a['ws'] for a in b]):+.3f}, slices {med([a['n'] for a in b]):.0f}, regions {sorted(set(a['cr'] for a in b))}")

# same unit index in both builds (units 0..119): how much did each array lose?
common = sorted(set(A1) & set(A2))
d = [A2[u]['ws'] - A1[u]['ws'] for u in common]
print(f"\nsame units 0..{max(common)}: slack change median {med(d):+.3f}, p10 {sorted(d)[len(d)//10]:+.3f}, p90 {sorted(d)[9*len(d)//10]:+.3f}; arrays that got worse {sum(1 for x in d if x < 0)} of {len(d)}")
dn = [A2[u]['n'] - A1[u]['n'] for u in common]
print(f"same units: slices/array change median {med(dn):+.0f}")
moved = sum(1 for u in common if A1[u]['cr'] != A2[u]['cr'])
print(f"same units whose main clock region changed: {moved} of {len(common)}")
# fill per region, both builds
print('\nclock region fill (slices used %) 120 -> 136, regions that changed by >= 5 points:')
for cr in sorted(F2, key=lambda c: (int(re.search(r'Y(\d+)', c).group(1)), int(re.search(r'X(\d+)', c).group(1)))):
    if abs(F2[cr] - F1.get(cr, 0)) >= 0.05:
        print(f"  {cr}: {100*F1.get(cr,0):.0f} -> {100*F2[cr]:.0f}")
