import re,collections,statistics as st
U={}
for l in open('uram.txt'):
    f=l.split(); u=int(f[2]); a=[x.split(':') for x in f[3:]]
    U[u]=(int(a[0][1]), sum(int(x[2]) for x in a)/len(a))
w=collections.defaultdict(lambda:1.0); n=collections.Counter()
for l in open('detail350.txt'):
    f=l.split(); s,e=f[14],f[15]
    if '/arr/chain/' in e and '/arr/chain/' in s:
        u=int(re.search(r'units\[(\d+)\]',e).group(1)); w[u]=min(w[u],float(f[0])); n[u]+=1
cols=collections.Counter(v[0] for v in U.values()); print("arrays per URAM column (RPM_X):",dict(sorted(cols.items())))
def corr(x,y):
    mx,my=st.mean(x),st.mean(y); sx=sum((a-mx)**2 for a in x)**.5; sy=sum((b-my)**2 for b in y)**.5
    return sum((a-mx)*(b-my) for a,b in zip(x,y))/(sx*sy)
ws=[w[u] for u in range(100)]; ns=[n[u] for u in range(100)]
for R in (15,30,60):
    nb=[sum(1 for v in U if v!=u and U[v][0]==U[u][0] and abs(U[v][1]-U[u][1])<=R) for u in range(100)]
    print(f"R=+-{R}: mean neighbours {st.mean(nb):.1f}  corr(nb, worst PE slack)={corr(nb,ws):+.2f}  corr(nb, #PE endpoints)={corr(nb,ns):+.2f}")
    g=collections.defaultdict(list)
    for u in range(100): g[nb[u]].append(w[u])
    print("   neighbours -> (arrays, median worst slack):", {k:(len(v),round(st.median(v),3)) for k,v in sorted(g.items())})
# also cross-column: neighbours in adjacent columns within same rows (any column within 700 RPM_X)
for c in sorted(cols):
    v=[w[u] for u in U if U[u][0]==c]; print("column",c,"arrays",len(v),"median worst",round(st.median(v),3),"mean PE endpoints",round(st.mean(n[u] for u in U if U[u][0]==c),1))
# gap to nearest neighbour on same column
gap=[min([abs(U[v][1]-U[u][1]) for v in U if v!=u and U[v][0]==U[u][0]] or [999]) for u in range(100)]
print("corr(nearest gap, worst slack)=%+.2f" % corr(gap,ws))
for lo,hi in ((0,2),(2,20),(20,40),(40,999)):
    v=[ws[u] for u in range(100) if lo<=gap[u]<hi]
    if v: print(f"nearest same-column array {lo}-{hi} RPM rows away: {len(v)} arrays, median worst {st.median(v):+.3f}")
