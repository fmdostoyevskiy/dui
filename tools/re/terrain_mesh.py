"""The triangles the game's terrain rays and height queries use, out of a map package (Maps/WarGame/PC/*.dat).

  python3 terrain_mesh.py MAP.dat OUT     writes OUT.terrainonly and OUT.objectsonly: 9 floats (x, y, height) per triangle

Format and what it was checked against: los-notes.md, "Terrain mesh". terrain_rays.c compares height grids with it."""
import struct,sys,zlib
from array import array
def walk(path):
    f=open(path,'rb'); h=f.read(0x40)
    assert h[:4]==b'edat',h[:8]
    dictoff,dictlen,fileoff,filelen=struct.unpack_from('<IIII',h,0x19)
    f.seek(dictoff); d=f.read(dictlen)
    out=[]
    def cstr(o):
        e=d.index(b'\0',o); return d[o:e].decode('latin1'),e+1
    def rec(pos,prefix,end):
        while pos<end:
            group,size=struct.unpack_from('<II',d,pos)
            nxt=pos+size if size else end
            if group==0:
                off,ln=struct.unpack_from('<QQ',d,pos+8)
                name,_=cstr(pos+8+16+16)
                out.append((prefix+name,off+fileoff,ln))
            else:
                name,_=cstr(pos+8)
                rec(pos+group,prefix+name,nxt)
            pos=nxt
    rec(0xA,'',dictlen)
    return out
def inf(b,usize):
    o=zlib.decompressobj(); r=o.decompress(b,usize); assert len(r)==usize,(len(r),usize); return r
def props(d):
    # sequence of {id,type,value} until the blob
    pos=0x38; out=[]
    while True:
        i,t=struct.unpack_from('<II',d,pos)
        if t in(3,0xb,0,0x14): break
        pos+=1
    while pos<len(d):
        i,t=struct.unpack_from('<II',d,pos); pos+=8
        if t==0: out.append((i,d[pos])); pos+=1
        elif t==3: out.append((i,struct.unpack_from('<I',d,pos)[0])); pos+=4
        elif t==0xb: out.append((i,struct.unpack_from('<3f',d,pos))); pos+=12
        elif t==0x14:
            n=struct.unpack_from('<I',d,pos)[0]; out.append((i,(pos+4,n))); pos+=4+n; break
        else: raise Exception((i,t,hex(pos)))
    return out
def vertices(b,off):
    cs,us=struct.unpack_from('<II',b,off); r=inf(b[off+8:off+4+cs],us)
    n,m=struct.unpack_from('<II',r); D=struct.unpack_from('<%dH'%(3*n),r,8); q=8+6*n
    base=[0,0]
    for i in range(2,n):
        c=r[q]; q+=1
        if c==0: base.append(i-1)
        else: base.append(i-(((c&0x7f)<<8)|r[q])); q+=1
    p=[(0,0,0)]*n
    m&=0xffff
    for i in range(n):
        a=p[base[i]] if i else (0,0,0)
        p[i]=((a[0]+D[3*i])&m,(a[1]+D[3*i+1])&m,(a[2]+D[3*i+2])&m)
    return p
def indices(b,off):
    n,cs=struct.unpack_from('<II',b,off); raw=b[off+8:off+4+cs]
    us=struct.unpack_from('<I',b,off+8)[0]; r=inf(b[off+12:off+8+cs],us)
    mru=list(range(8)); last=0; pos=0; out=[]
    def nib():
        nonlocal pos
        v=r[pos>>1]; v=v>>4 if pos&1 else v&15; pos+=1; return v
    def byte():
        nonlocal pos
        k=pos>>1
        v=((r[k+1]&15)|(r[k]&0xf0)) if pos&1 else r[k]; pos+=2; return v
    for _ in range(n):
        c=nib()
        if c<8: v=mru.pop(c)
        else:
            if c<15: v=last+(c&7)
            else:
                e=byte()
                v=last+(e-64 if e<=0x80 else (((e&0x7f)-64)<<8)+byte())
            mru.pop()
        mru.insert(0,v); last=v; out.append(v)
    return out
def load(d):
    P=props(d); o,n=P[-1][1]; b=d[o:o+n]
    vec=[x for i,x in P if isinstance(x,tuple) and len(x)==3]
    lo,hi=(vec if len(vec)==2 else ((0,0,0),vec[0]))
    nums=[x for i,x in P if isinstance(x,int)]
    ntri=nums[0]; pages=[x for x in nums[1:] if x][-1]
    # the blob: vertex pages, their offsets; index pages, their offsets; two more such sections; tree nodes
    vt,s2,t2=sorted(nums[1:9])[:3]
    tab=lambda t:struct.unpack_from('<%dI'%pages,b,t)
    V,T2=tab(vt),tab(t2)
    sc=[(hi[k]-lo[k])/32767 for k in range(3)]
    out=array('f'); cnt=0
    for i in range(pages):
        v=[(lo[0]+p[0]*sc[0],lo[1]+p[1]*sc[1],lo[2]+p[2]*sc[2]) for p in vertices(b,V[i])]
        ix=indices(b,s2+T2[i])
        assert max(ix)<len(v),(i,max(ix),len(v))
        for k in ix: out.extend(v[k])
        cnt+=len(ix)//3
    return ntri,cnt,out
if __name__=='__main__':
    if len(sys.argv)!=3: sys.exit(__doc__)
    path,out=sys.argv[1:3]
    f=open(path,'rb')
    for n,o,l in walk(path):
        for key in ('terrainonly','objectsonly'):
            if n.endswith('occlusioninfo_%s.kdt'%key):
                f.seek(o); d=f.read(l); a,c,t=load(d); print(out,key,a,c); t.tofile(open(out+'.'+key,'wb'))
