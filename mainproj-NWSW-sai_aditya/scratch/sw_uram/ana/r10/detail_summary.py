import re,collections,statistics as st
exec(open('cat_paths.py').read().split('g=collections')[0])
g=collections.defaultdict(list)
for l in open('detail350.txt'):
    f=l.split()
    if len(f)<16: continue
    sl,lv,dp,lg,nt,sk,un,mf=map(float,f[:8]); sx,sy=int(f[8]),int(f[9]); ex,ey=int(f[11]),int(f[12]); s,e=f[14],f[15]
    d=abs(sx-ex)+abs(sy-ey) if sx>=0 and ex>=0 else -1
    g[cat(s,e)[:2]].append((sl,lv,dp,lg,nt,sk,un,mf,d))
m=lambda v:st.median(v)
print("cat   n   slack  dp    logic  net   skew  unc   fanout dist  | worst-50: skew net dist")
for k in sorted(g):
    v=g[k]; w=sorted(v)[:50]
    col=lambda vv,i:m([x[i] for x in vv])
    print(f"{k:3s} {len(v):5d} {col(v,0):+.3f} {col(v,2):.3f} {col(v,3):.3f} {col(v,4):.3f} {col(v,5):+.3f} {col(v,6):.3f} {col(v,7):5.0f} {col(v,8):5.0f} | {col(w,5):+.3f} {col(w,4):.3f} {col(w,8):.0f}")
# A paths: skew distribution, and net delay vs distance
A=[x for k in ('A1','A2','A3') for x in g[k]]
sk=sorted(x[5] for x in A); print("A skew pct 0/10/50/90/100:",[sk[int(p*(len(sk)-1))] for p in (0,.1,.5,.9,1)])
for lo,hi in ((0,2),(2,5),(5,10),(10,20),(20,999)):
    v=[x for x in A if lo<=x[8]<hi]
    if v: print(f"A dist {lo}-{hi}: n={len(v)} net_med={m([x[4] for x in v]):.3f} logic_med={m([x[3] for x in v]):.3f} slack_med={m([x[0] for x in v]):+.3f} neg333={sum(x[0]<0 for x in v)}")
