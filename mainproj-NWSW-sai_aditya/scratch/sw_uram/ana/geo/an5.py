import gzip,re,sys,collections as C,statistics as S
od=sys.argv[1]
pos={};cr={};typ={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); cr[f[0]]=f[4]; typ[f[0]]=f[1]
slices=[s for s in pos if typ[s].startswith('SLICE')]
def grp(r):
    if r.startswith('arr/chain/'): return 'P'
    if r.startswith('seg['): return 'O'
    return 'X'
S_=C.defaultdict(lambda:C.Counter()); lut=C.Counter(); ff=C.Counter(); ou=C.defaultdict(set); pes=C.defaultdict(set); pe_g=C.defaultdict(lambda:C.defaultdict(list))
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)<4 or f[3] not in pos or not typ[f[3]].startswith('SLICE'): continue
    u=int(f[0]); g=grp(f[1]); s=f[3]; S_[s][g]+=1
    if f[2].startswith('LUT'): lut[s]+=1
    if f[2].startswith('FD'): ff[s]+=1
    if g=='O': ou[s].add(u)
    if g=='P':
        m=re.search(r'chain/g\[(\d+)\]',f[1])
        if m: pes[u].add(s); pe_g[u][int(m.group(1))].append((s,f[1]))
fo=set()
for l in open(od+'/foreign.txt'):
    a=l.split()
    if a[0] in pos and typ[a[0]].startswith('SLICE'): fo.add(a[0])
only=sum(1 for s,c in S_.items() if set(c)=={'O'} and s not in fo)
op=[s for s,c in S_.items() if c['O']]
pp=[s for s,c in S_.items() if c['P']]
print('slices with opbuf FF %d (%.1f%% of device); opbuf-ONLY slices %d; slices holding both PE and opbuf %d'%(len(op),100*len(op)/len(slices),only,sum(1 for s in pp if S_[s]['O'])))
print('avg FF in opbuf slices %.1f /16; avg LUT in PE slices %.1f /8; avg FF in PE slices %.1f /16'%(S.mean(ff[s] for s in op),S.mean(lut[s] for s in pp),S.mean(ff[s] for s in pp)))
w={}
for l in gzip.open(od+'/paths.txt.gz','rt'):
    f=l.split(); a,b=f[6],f[7]; m=re.search(r'units\[(\d+)\]\.u/arr/chain',b)
    if m and '/arr/chain' in a: u=int(m.group(1)); w[u]=min(w.get(u,9),float(f[0]))
def corr(x,y):
    mx,my=S.mean(x),S.mean(y);a=sum((p-mx)*(q-my) for p,q in zip(x,y));b=(sum((p-mx)**2 for p in x)*sum((q-my)**2 for q in y))**.5
    return a/b if b else 0
def rk(v):
    o=sorted(range(len(v)),key=lambda i:v[i]);r=[0]*len(v)
    for k,i in enumerate(o):r[i]=k
    return r
us=[u for u in sorted(pes) if u in w]
intr=[100*sum(1 for s in pes[u] if ou.get(s,set())-{u})/len(pes[u]) for u in us]; ws=[w[u] for u in us]
print('arrays with failing PE paths %d; PE slices also holding OTHER arrays opbuf: median %.1f%% max %.1f%%; spearman with slack %+.2f'%(len(us),S.median(intr),max(intr),corr(rk(intr),rk(ws))))
for lo,hi in ((0,20),(20,40),(40,60),(60,101)):
    v=[a for a,b in zip(ws,intr) if lo<=b<hi]
    if v: print('  intrusion %3d-%3d%%: %3d arrays median worst %+.3f'%(lo,hi,len(v),S.median(v)))
reg=C.defaultdict(lambda:[0,0])
for s,c in S_.items(): reg[cr[s]][0]+=c['O']; reg[cr[s]][1]+=c['P']
print('opbuf FF by region (top 12): region opbuf PEcells')
for r,v in sorted(reg.items(),key=lambda kv:-kv[1][0])[:12]: print('  %-5s %6d %7d'%(r,v[0],v[1]))
if len(sys.argv)>2:
    print('OUTLIERS: u g nCells HPWL strayed(>300 from PE median) strayRegions strayClasses')
    for u in map(int,sys.argv[2].split(',')):
        rows=[]
        for g,v in pe_g[u].items():
            X=[pos[s][0] for s,_ in v];Y=[pos[s][1] for s,_ in v];mx,my=S.median(X),S.median(Y)
            st=[(s,n) for s,n in v if abs(pos[s][0]-mx)+abs(pos[s][1]-my)>300]
            rows.append((max(X)-min(X)+max(Y)-min(Y),g,len(v),st,(mx,my)))
        rows.sort(key=lambda r:-r[0])
        print(' unit',u,'PEs with HPWL>1000:',sum(r[0]>1000 for r in rows))
        for h,g,n,st,m in rows[:2]:
            print('   g%d cells %d HPWL %d median(%.0f,%.0f) strayed %d regions %s classes %s'%(g,n,h,m[0],m[1],len(st),dict(C.Counter(cr[s] for s,_ in st).most_common(3)),dict(C.Counter(re.sub(r'\[\d+\]','',x.split('/')[-1])[:14] for _,x in st).most_common(4))))
