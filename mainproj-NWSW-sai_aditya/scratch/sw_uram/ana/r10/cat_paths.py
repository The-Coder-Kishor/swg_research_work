import re,collections,statistics as st
base='level0_i/ulp/sw_kernel_1/inst/core/core/'
def cat(s,e):
    if '/arr/chain/' in e:
        if 'mclr' in s: return 'C mclr reset fanout -> PE a_max/h_max R'
        if '/arr/chain/' in s:
            ms=re.search(r'/g\[(\d+)\]',s); me=re.search(r'/g\[(\d+)\]',e)
            if ms and me: return 'A1 PE loop, same PE' if ms.group(1)==me.group(1) else 'A2 PE loop, PE k -> k+1'
            return 'A3 chain input reg -> PE0'
        if 'tbase' in s: return 'F array control'
        return 'A? other->chain'
    if 'en_rep' in s or ('op_valid' in s and 'en_rep' in e): return 'B unit capture enable (op_valid->en_rep->opbuf CE)'
    if 'mclr' in s: return 'C mclr reset fanout -> PE a_max/h_max R'
    if '/cap2/' in s or '/cap2/' in e or 'sel2' in s or 'go2' in s: return 'E final capture cap2 + LUTRAM fifo'
    if 'grp[' in s or 'grp[' in e: return 'D group capture (sel/selr/cap/go/lack)'
    if 'units[' in s or 'units[' in e or 'stage[' in s: return 'F array/unit control, dispatch'
    return 'G shell/other'
g=collections.defaultdict(list)
for l in open('pop350.txt'):
    sl,lv,c,sc,s,e=l.split(); g[cat(s,e)].append((float(sl),int(lv)))
print(f"{'category':55s} {'n':>5s} {'<0@333':>7s} {'worst':>7s} {'median':>7s} levels")
for k in sorted(g):
    v=g[k]; sls=[x[0] for x in v]
    print(f"{k:55s} {len(v):5d} {sum(x<0 for x in sls):7d} {min(sls):+7.3f} {st.median(sls):+7.3f} {min(x[1] for x in v)}-{max(x[1] for x in v)}")
print(sum(len(v) for v in g.values()), sum(sum(x[0]<0 for x in v) for v in g.values()))
# slack bands per category for the worst 200 / 954
