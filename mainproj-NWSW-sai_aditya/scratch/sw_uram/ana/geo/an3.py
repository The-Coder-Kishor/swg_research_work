import gzip,re,sys,collections as C,statistics as S
od=sys.argv[1]
pos={};cr={};typ={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); cr[f[0]]=f[4]; typ[f[0]]=f[1]
cells=C.defaultdict(list)
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)>=4 and f[3] in pos and typ[f[3]].startswith('SLICE'): cells[int(f[0])].append((f[1],f[2],f[3]))
def cls(rel):
    rel=rel.replace('arr/','',1) if rel.startswith('arr/') else rel
    rel=re.sub(r'\[\d+\]','[]',rel); rel=re.sub(r'_\d+','_N',rel); p=rel.split('/')
    return '/'.join(p[:3]) if p[0]=='chain' else '/'.join(p[:2])
cent={}
for u,v in cells.items():
    p=[pos[s] for r,_,s in v if 'chain/g[' in r]; cent[u]=(S.median(a for a,b in p),S.median(b for a,b in p))
TH=600
far=C.Counter();tot=C.Counter();farunits=C.defaultdict(set);dist=C.defaultdict(list);refs=C.defaultdict(C.Counter)
for u,v in cells.items():
    cx,cy=cent[u]
    for r,ref,s in v:
        c=cls(r); tot[c]+=1; d=abs(pos[s][0]-cx)+abs(pos[s][1]-cy); dist[c].append(d)
        if d>TH: far[c]+=1; farunits[c].add(u); refs[c][ref]+=1
print('cells total',sum(tot.values()),'farther than',TH,'RPM from own chain centre:',sum(far.values()),'(%.2f%%)'%(100*sum(far.values())/sum(tot.values())))
print('class, total, far, far%, arrays with far cells, median dist, top refs')
for c,n in far.most_common(22):
    print('%-46s %7d %6d %5.1f %3d %6.0f %s'%(c[:46],tot[c],n,100*n/tot[c],len(farunits[c]),S.median(dist[c]),dict(refs[c].most_common(3))))
# what is each array's presence in central regions
cen={'X2Y4','X3Y4','X2Y5','X3Y5','X2Y6','X3Y6'}
inc=C.Counter()
for u,v in cells.items():
    for r,ref,s in v:
        if cr[s] in cen: inc[cls(r)]+=1
print('cells in central regions by class:'); 
for c,n in inc.most_common(10): print('  %-46s %d'%(c[:46],n))
