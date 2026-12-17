"""Offline analysis of stamping stage 1 (stamp_s1.tcl output).

Answers, for the new checkpoint:
  1. which arrays already meet the real constraint on their own PE paths (template candidates)
  2. whether array cell names map one-to-one between arrays (exact, or after dropping __NNN suffixes)
  3. for each template candidate and each other array on the same URAM column: if the template's
     placement is shifted so its URAM pair lands on the target's URAM pair, does every site exist with
     the same site type and tile type, and how many of those sites hold non-array cells or other arrays.
usage: python stamp_s1_ana.py <dir with arrays.txt cells.txt.gz sites.txt.gz foreign.txt>
"""
import gzip, re, sys, collections, statistics as st

d = sys.argv[1] if len(sys.argv) > 1 else '.'

arr = {}
for l in open(f'{d}/arrays.txt'):
    f = l.split()
    u = int(f[0]); w = f[2]; sk = f[4]; neg = int(f[6]); nc = int(f[8])
    arr[u] = (None if w == 'NA' else float(w), None if sk == 'NA' else float(sk), neg, nc)

cells = collections.defaultdict(list)           # u -> [(rel, ref, loc, bel)]
with gzip.open(f'{d}/cells.txt.gz', 'rt') as fh:
    for l in fh:
        f = l.split()
        u = int(f[0]); rel = f[1]; ref = f[2]
        loc = f[3] if len(f) > 3 else ''
        bel = f[4] if len(f) > 4 else ''
        cells[u].append((rel, ref, loc, bel))

sites = {}                                    # site -> (type, x, y, cr, tiletype)
byrpm = {}
with gzip.open(f'{d}/sites.txt.gz', 'rt') as fh:
    for l in fh:
        s, t, x, y, cr, tt = l.split()
        sites[s] = (t, int(x), int(y), cr, tt)
        byrpm[(t, int(x), int(y))] = s

foreign = {}
for l in open(f'{d}/foreign.txt'):
    s, n = l.split(); foreign[s] = int(n)

arrsite = collections.defaultdict(set)        # site -> arrays using it
for u, cl in cells.items():
    for rel, ref, loc, bel in cl:
        if loc: arrsite[loc].add(u)

# ---- 1. per-array slack ----
ws = sorted((v[0], u) for u, v in arr.items() if v[0] is not None)
print('== per-array worst PE slack at the build constraint')
print('  arrays with worst >= 0 (meet the constraint on their own):', sum(1 for w, u in ws if w >= 0), 'of', len(ws))
print('  best 10:', [(u, w) for w, u in ws[::-1][:10]])
print('  worst 10:', [(u, w) for w, u in ws[:10]])
print('  median', round(st.median(w for w, u in ws), 3))
print('  cell counts per array:', collections.Counter(v[3] for v in arr.values()).most_common(5))

# ---- URAM anchors ----
anchor = {}
for u, cl in cells.items():
    us = sorted((sites[loc][2], sites[loc][1], loc) for rel, ref, loc, bel in cl if ref.startswith('URAM') and loc in sites)
    if us:
        anchor[u] = (us[0][1], us[0][0], tuple(y - us[0][0] for y, x, s in us))   # (rpm_x, rpm_y of lowest URAM, relative rows)
cols = collections.defaultdict(list)
for u, a in anchor.items(): cols[a[0]].append(u)
print('== arrays per URAM column (RPM_X):', {k: len(v) for k, v in sorted(cols.items())})
print('   URAM pair shapes (relative rows):', collections.Counter(a[2] for a in anchor.values()).most_common(6))

# ---- 2. name mapping ----
def names(u, strip):
    out = []
    for rel, ref, loc, bel in cells[u]:
        out.append(re.sub(r'__\d+$', '', rel) if strip else rel)
    return out
print('== name mapping between arrays')
ref_u = ws[-1][1]
for strip in (False, True):
    a = names(ref_u, strip); ca = collections.Counter(a)
    dup = sum(1 for k, v in ca.items() if v > 1)
    res = []
    for w, u in ws[:5] + ws[-3:-1]:
        b = collections.Counter(names(u, strip))
        common = sum((ca & b).values())
        res.append((u, round(common / max(len(a), 1), 4)))
    print(f'  strip_suffix={strip}: names in array {ref_u}: {len(a)}, duplicate names {dup}, matched fraction vs others {res}')

# ---- 3. footprint compatibility ----
def compat(t, k):
    tx, ty, tshape = anchor[t]; kx, ky, kshape = anchor[k]
    if tx != kx: return None
    dy = ky - ty
    miss = ttm = forn = oth = 0
    for rel, ref, loc, bel in cells[t]:
        if loc not in sites: continue
        typ, x, y, cr, tt = sites[loc]
        dst = byrpm.get((typ, x, y + dy))
        if dst is None: miss += 1; continue
        if sites[dst][4] != tt: ttm += 1; continue
        if foreign.get(dst, 0): forn += 1
        if arrsite.get(dst, set()) - {k}: oth += 1
    return dy, tshape == kshape, miss, ttm, forn, oth

print('== footprint compatibility (cells whose shifted site is missing / wrong tile type / holds non-array cells / holds another array)')
for col, us in sorted(cols.items()):
    cand = sorted(((arr[u][0], u) for u in us if arr.get(u) and arr[u][0] is not None), reverse=True)[:2]
    for w, t in cand:
        rows = []
        for k in us:
            if k == t: continue
            r = compat(t, k)
            if r: rows.append((k, arr[k][0]) + r)
        clean = [r for r in rows if r[4] == 0 and r[5] == 0 and r[3]]
        print(f'  column {col}: template {t} (worst {w:+.3f}), targets {len(rows)}, clean footprint (same URAM shape, no missing/tile mismatch) {len(clean)}')
        for r in sorted(rows, key=lambda r: r[1])[:8]:
            print(f'     target {r[0]:3d} worst {r[1]:+.3f} dy {r[2]:5d} same_uram_shape {r[3]} missing {r[4]} tile_mismatch {r[5]} non_array_occupied {r[6]} other_array_occupied {r[7]}')
