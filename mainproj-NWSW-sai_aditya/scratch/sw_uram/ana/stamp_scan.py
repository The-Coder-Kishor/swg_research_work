"""Find free destinations for a template array's whole footprint (URAMs included).

For template T, try every shift (dx from the set of URAM-column offsets, dy over all rows) and count
template cells whose destination site is missing, has another tile type, holds non-array cells, or
holds cells of other arrays. Prints the cleanest shifts and a greedy set of non-overlapping ones.
usage: python stamp_scan.py <s1 dir> <T> [n_pick]
"""
import gzip, sys, collections

s1, T = sys.argv[1], int(sys.argv[2])
npick = int(sys.argv[3]) if len(sys.argv) > 3 else 12
prefix = sys.argv[4] if len(sys.argv) > 4 else ''   # e.g. chain/ to stamp only the PE chain

tcells = []
arrsite = collections.defaultdict(set)
with gzip.open(f'{s1}/cells.txt.gz', 'rt') as fh:
    for l in fh:
        f = l.split()
        u = int(f[0]); loc = f[3] if len(f) > 3 else ''
        if loc: arrsite[loc].add(u)
        if u == T and loc and f[1].startswith(prefix): tcells.append((f[2], loc))
sites, byrpm = {}, {}
with gzip.open(f'{s1}/sites.txt.gz', 'rt') as fh:
    for l in fh:
        s, t, x, y, cr, tt = l.split()
        sites[s] = (t, int(x), int(y), cr, tt); byrpm[(t, int(x), int(y))] = s
foreign = {}
for l in open(f'{s1}/foreign.txt'):
    s, n = l.split(); foreign[s] = int(n)

tsites = sorted(set(loc for ref, loc in tcells if loc in sites))
tinfo = [(sites[s], s) for s in tsites]
ux = sorted(set(sites[s][1] for s in sites if sites[s][0].startswith('URAM')))
tux = 944 if T == 4 else min(sites[s][1] for s in tsites)  # template URAM column (unit 4 sits on 944)
ys = [i[0][2] for i in tinfo]
xs = [i[0][1] for i in tinfo]
print(f'template {T} prefix "{prefix}": {len(tcells)} placed cells on {len(tsites)} sites, rows {min(ys)}..{max(ys)}, cols {min(xs)}..{max(xs)}; URAM columns {ux}')

res = []
for cx in ux:
    dx = cx - tux
    for dy in range(-1000, 1001):
        miss = ttm = forn = oth = 0
        users = set()
        bad = False
        for (typ, x, y, cr, tt), s in tinfo:
            d = byrpm.get((typ, x + dx, y + dy))
            if d is None:
                miss += 1
                if miss > 0: bad = True; break
                continue
            if sites[d][4] != tt:
                ttm += 1; bad = True; break
            if foreign.get(d, 0): forn += 1
            o = arrsite.get(d, set()) - {T}
            if o: oth += 1; users |= o
        if bad or (dx == 0 and dy == 0): continue
        res.append((forn + oth, forn, oth, dx, dy, tuple(sorted(users))))
res.sort()
print(f'valid shifts (all sites exist, same tile types): {len(res)}')
print('cleanest 15: (occupied sites total, non-array, other-array, dx, dy, arrays touched)')
for r in res[:15]: print('  ', r[:5], r[5][:8])

# greedy non-overlapping picks
picked = []
used = set()
for r in res:
    occ, forn, oth, dx, dy, users = r
    dsts = set()
    for (typ, x, y, cr, tt), s in tinfo:
        dsts.add(byrpm[(typ, x + dx, y + dy)])
    if dsts & used: continue
    picked.append(r); used |= dsts
    if len(picked) >= npick: break
print(f'greedy non-overlapping picks ({len(picked)}):')
for r in picked: print('  ', r[:5], 'touches arrays', r[5][:10])
