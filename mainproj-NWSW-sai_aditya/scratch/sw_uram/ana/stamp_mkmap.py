"""Build stamping maps from stage-1 data.

For template array T and each target K (same URAM column), shift every placed template cell so the
template's lowest URAM lands on the target's lowest URAM, and write map_K.txt:
    <template rel name> <target rel name> <destination site> <BEL>
Names are matched exactly (rel name below .../arr/); if that leaves cells unmatched, the trailing
__NNN uniquifier is dropped and matched again (only where the stripped name is unique in both arrays).
Cells whose destination site is missing or has a different tile type are left out (the placer will
place them) and counted.
usage: python stamp_mkmap.py <s1 dir> <out dir> <T> <K1> [K2 ...]
"""
import gzip, re, sys, os, collections

s1, od, T = sys.argv[1], sys.argv[2], int(sys.argv[3])
targets = [int(x) for x in sys.argv[4:]]
os.makedirs(od, exist_ok=True)

cells = collections.defaultdict(list)
with gzip.open(f'{s1}/cells.txt.gz', 'rt') as fh:
    for l in fh:
        f = l.split()
        u = int(f[0])
        if u != T and u not in targets: continue
        cells[u].append((f[1], f[2], f[3] if len(f) > 3 else '', f[4] if len(f) > 4 else ''))

sites, byrpm = {}, {}
with gzip.open(f'{s1}/sites.txt.gz', 'rt') as fh:
    for l in fh:
        s, t, x, y, cr, tt = l.split()
        sites[s] = (t, int(x), int(y), cr, tt); byrpm[(t, int(x), int(y))] = s

def anchor(u):
    us = sorted((sites[loc][2], sites[loc][1]) for rel, ref, loc, bel in cells[u] if ref.startswith('URAM') and loc in sites)
    return us[0][1], us[0][0]

def strip(n): return re.sub(r'__\d+$', '', n)

tx, ty = anchor(T)
tcells = cells[T]
for K in targets:
    kx, ky = anchor(K)
    if kx != tx:
        print(f'K={K}: different URAM column, skipped'); continue
    dy = ky - ty
    kref = {rel: ref for rel, ref, loc, bel in cells[K]}
    kstrip = collections.Counter(strip(r) for r in kref)
    kbystrip = {strip(r): r for r in kref if kstrip[strip(r)] == 1}
    tstrip = collections.Counter(strip(r) for r, *_ in tcells)
    n = exact = stripped = unmatched = refdiff = nosite = ttm = 0
    used = set()
    with open(f'{od}/map_{K}.txt', 'w', newline='\n') as out:
        for rel, ref, loc, bel in tcells:
            if not loc or loc not in sites: continue
            n += 1
            if rel in kref and rel not in used:
                kr = rel; exact += 1
            elif tstrip[strip(rel)] == 1 and strip(rel) in kbystrip and kbystrip[strip(rel)] not in used:
                kr = kbystrip[strip(rel)]; stripped += 1
            else:
                unmatched += 1; continue
            if kref[kr] != ref:
                refdiff += 1; continue
            typ, x, y, cr, tt = sites[loc]
            dst = byrpm.get((typ, x, y + dy))
            if dst is None: nosite += 1; continue
            if sites[dst][4] != tt: ttm += 1; continue
            used.add(kr)
            out.write(f'{rel} {kr} {dst} {bel}\n')
    print(f'K={K} dy={dy}: template cells {n}, target cells {len(kref)}, mapped exact {exact}, by stripped name {stripped}, '
          f'unmatched {unmatched}, type differs {refdiff}, no site {nosite}, tile mismatch {ttm}, written {len(used)}')
