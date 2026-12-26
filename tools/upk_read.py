"""Read an Unreal Engine 3 workshop map (.upk, package version 868, uncompressed) without the game.
Checked on Neon Heights Rings only. Needs numpy."""
import math, struct
import numpy as np
r = struct.unpack_from

class U:
    def __init__(s,p):
        d=s.d=open(p,"rb").read()
        s.tag,s.ver,s.lic,s.hs=r('<IHHI',d,0); o=12
        n=r('<i',d,o)[0]; s.folder=d[o+4:o+4+n]; o+=4+n
        s.flags,s.nc,s.no,s.ec,s.eo,s.ic,s.io,s.dep=r('<IIIIIIII',d,o); s.sumend=o+32
    def fstr(s,o):
        n=struct.unpack_from('<i',s.d,o)[0]
        if n>=0: return s.d[o+4:o+4+n-1].decode('latin1') if n else '',o+4+n
        return s.d[o+4:o+4-2*n-2].decode('utf-16le'),o+4-2*n
    def tables(s):
        d=s.d;o=s.no;s.names=[]
        for i in range(s.nc):
            t,o=s.fstr(o);s.names.append(t);o+=8
        o=s.io;s.imps=[]
        for i in range(s.ic):
            a=r('<iiiiiii',d,o);s.imps.append((s.nm(a[2],a[3]),a[4],s.nm(a[5],a[6])));o+=28
        o=s.eo;s.exps=[]
        for i in range(s.ec):
            c,su,ou,n,nn,ar=r('<iiiiii',d,o);fl=r('<Q',d,o+24)[0];sz,off=r('<ii',d,o+32);ef,ng=r('<ii',d,o+40);
            o+=48+4*ng+16+4
            s.exps.append(dict(cls=c,outer=ou,name=s.nm(n,nn),arch=ar,size=sz,off=off))
    def nm(s,a,b): return s.names[a]+(f'_{b-1}' if b else '')
    def ref(s,i): return 'None' if i==0 else (s.exps[i-1]['name'] if i>0 else s.imps[-i-1][2])
    def cls(s,e): return s.ref(e['cls']) if e['cls'] else 'Class'
    def path(s,i):
        out=[]
        while i:
            if i>0:e=s.exps[i-1];out.append(e['name']);i=e['outer']
            else:e=s.imps[-i-1];out.append(e[2]);i=e[1]
        return '.'.join(out[::-1])
TY={'IntProperty','FloatProperty','BoolProperty','ByteProperty','ObjectProperty','NameProperty','StrProperty','StructProperty','ArrayProperty','ComponentProperty','ClassProperty','InterfaceProperty','DelegateProperty','MapProperty'}
def props(u,o,end):
    d=u.d;out={}
    while True:
        if o+8>end: return None
        a,b=r('<ii',d,o)
        if not(0<=a<len(u.names)): return None
        n=u.nm(a,b)
        if n=='None': return out,o+8
        if o+24>end:return None
        t,tb,sz,ix=r('<iiii',d,o+8)
        if not(0<=t<len(u.names)) or u.names[t] not in TY or tb or sz<0 or o+24+sz>end+0:return None
        T=u.names[t];o+=24;v=None
        if T=='StructProperty':
            st=u.nm(*r('<ii',d,o));o+=8;raw=d[o:o+sz]
            if st in('Vector','Scale3D') and sz==12:v=r('<fff',raw)
            elif st=='Rotator':v=r('<iii',raw)
            else:v=(st,raw)
        elif T=='BoolProperty':v=d[o];o+=1
        elif T=='ByteProperty':
            o+=8;v=u.nm(*r('<ii',d,o)) if sz==8 else d[o]
        elif T=='IntProperty':v=r('<i',d,o)[0]
        elif T=='FloatProperty':v=r('<f',d,o)[0]
        elif T in('ObjectProperty','ComponentProperty','ClassProperty','InterfaceProperty'):v=('ref',r('<i',d,o)[0])
        elif T=='NameProperty':v=u.nm(*r('<ii',d,o))
        elif T=='StrProperty':v=u.fstr(o)[0]
        else:v=(T,d[o:o+sz])
        o+=sz
        out[n if ix==0 else f'{n}[{ix}]']=v
def obj(u,i):
    e=u.exps[i-1];s=e['off'];end=s+e['size']
    for k in list(range(4,80,2)):
        p=props(u,s+k,end)
        if p and (p[0] or k==4): return p[0],p[1],end
    return {},s+4,end
def arr_struct(u,raw,own_end=None):
    n=r('<i',raw,0)[0];o=4;out=[];
    class V:pass
    v=V();v.d=raw;v.names=u.names;v.nm=u.nm;v.fstr=lambda o:U.fstr(v,o)
    for _ in range(n):
        p=props(v,o,len(raw))
        if not p:break
        out.append(p[0]);o=p[1]
    return out
def arr_int(raw):
    n=r('<i',raw,0)[0];return list(r(f'<{n}i',raw,4))

def rot(R):
    """Unreal rotator to a matrix whose rows are forward, right, up."""
    p,y,ro=[x*math.pi/32768 for x in R]
    cp,sp,cy,sy,cr,sr=math.cos(p),math.sin(p),math.cos(y),math.sin(y),math.cos(ro),math.sin(ro)
    return np.array([[cp*cy,cp*sy,sp],[sr*sp*cy-cr*sy,sr*sp*sy+cr*cy,-sr*cp],[-(cr*sp*cy+sr*sy),cy*sr-cr*sp*sy,cr*cp]])

def scale(actor, comp=None):
    s=np.array(actor.get('DrawScale3D',(1,1,1)))*actor.get('DrawScale',1.0)
    if comp:  # the component has its own scale (11.24 on the rings): leaving it out makes rings 11x too small
        s=s*comp.get('Scale',1.0)*np.array(comp.get('Scale3D',(1,1,1)))
    return s

def to_world(actor, v, comp=None):
    return ((v-np.array(actor.get('PrePivot',(0,0,0))))*scale(actor,comp))@rot(actor.get('Rotation',(0,0,0)))+np.array(actor.get('Location',(0,0,0)))

def static_mesh(u, i):
    """Collision triangles and vertices of a StaticMesh export, in local units."""
    d=u.d; p,o,end=obj(u,i); o+=28+4+24
    es,n=r('<ii',d,o); o+=8+es*n
    es,nt=r('<ii',d,o); o+=8
    assert es==8, 'unexpected collision triangle size'
    tri=np.frombuffer(d,'<u2',nt*4,o).reshape(-1,4)[:,:3].astype('<i4'); o+=es*nt
    nv=int(tri.max())+1
    for m in range(o,end-16):
        if d[m:m+4]==b'\x0c\0\0\0':
            c=r('<i',d,m+4)[0]
            if nv<=c<200000 and r('<ii',d,m+8)==(12,c):
                return tri,np.frombuffer(d,'<f4',c*3,m+16).reshape(-1,3).astype(float)
    raise ValueError('vertex buffer not found')

def polys(u, i):
    """Polygons of a brush (trigger volumes), in local units."""
    d=u.d; e=u.exps[i-1]; end=e['off']+e['size']; q=e['off']+12; n=r('<i',d,q)[0]; q+=12
    for trailer in range(24,90,4):
        k=q; out=[]
        for _ in range(n):
            if k+52>end: break
            m=r('<i',d,k+48)[0]
            if not 3<=m<=64: break
            out.append(np.frombuffer(d,'<f4',3*m,k+52).reshape(-1,3).astype(float)); k+=52+12*m+trailer
        if len(out)==n and k==end: return out
    raise ValueError('could not read brush')
