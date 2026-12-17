"""Order-preserving flash compaction experiment, not a firmware writer.

Only restart inputs: physical bytes, geometry and trusted worker signature.
Synthetic native-shaped envelopes, stable reads, exclusive scratch, no CRC
collision/forged valid record. Reference search materializes candidate streams
on the host. Firmware would stream and scan only on reboot.
"""
from bisect import bisect_right
from collections import Counter
from itertools import accumulate
from random import Random
from zlib import crc32

rng = Random(234)
stats = Counter()
MAGIC, FOOT = bytes.fromhex('c0ffeead'),bytes.fromhex('cafefeed')
FF = b'\xff'
TAG = b'Dwn3'
SLOTS = (38,100)
N = 22
FM = 0xa1f1
def be(n,k=4): return n.to_bytes(k,'big')
def num(s): return int.from_bytes(s,'big')
def put(s,i,v): return s[:i]+v+s[i+len(v):]
def fields(r):
    packed=num(r[4:12])
    mask=(1<<21)-1
    return tuple(2*((packed>>shift)&mask) for shift in (42,21,0))

def positions(s,v,start=0):
    while (i:=s.find(v,start))>=0:
        if not i%2: yield i
        start=i+1

def parse(s,i):
    if s[i:i+4]!=MAGIC: return
    n=num(s[i+4:i+8])
    if n<152 or n%2 or i+n>len(s): return
    if s[i+n-4:i+n]!=FOOT and s[i+n-6:i+n-2]!=FOOT: return
    ident=num(s[i+20:i+22])
    if s[i+16] not in (254,255): return
    live=s[i+31]==255 if ident==0xf100 else s[i+16]==255
    return n,live,ident

def stream(s,i):
    while i<len(s) and s[i:i+4]==MAGIC:
        entry=parse(s,i)
        if not entry: return
        n,live,ident=entry
        if live: yield s[i:i+n]
        i+=n
    if s[i:]==FF*(len(s)-i): yield None

def pack(s,i=0):
    parts=list(stream(s,i))
    if parts and parts[-1] is None: return b''.join(parts[:-1])

class Device:
    def __init__(self,sizes,width,worker):
        self.edges=list(accumulate(sizes,initial=0))
        self.u=self.edges[-1]
        self.s=max(sizes)
        self.w=width
        self.worker=len(worker),crc32(worker)
        self.blank=FF*self.s

    def slot(self,p):
        for off in SLOTS:
            a=p+off
            if a+N<=self.edges[bisect_right(self.edges,a)]: return a
        raise AssertionError('no contiguous slot')

    def record(self,p,q,goal):
        assert not (p|q|len(goal))&1 and max(p,q,len(goal))<1<<22
        h=TAG+be(((p//2)<<42)|((q//2)<<21)|(len(goal)//2),8)+be(crc32(goal))
        return h+be(crc32(h))+bytes(self.w)+FF*(2-self.w)

    def find(self,m):
        hits=set()
        for i in positions(m,TAG):
            r=m[i:i+N]
            if len(r)!=N or r[20:]!=bytes(self.w)+FF*(2-self.w): continue
            if crc32(r[:16])!=num(r[16:20]): continue
            p,q,n=fields(r)
            length=self.worker[0]+256
            if (p|q|n)&1 or not (q<=p<=self.u-length and q+length<=n<=self.u): continue
            allowed=[self.slot(p),self.slot(q)]
            allowed.extend(self.u+a-self.edges[bisect_right(self.edges,a)-1] for a in allowed[:])
            if i in allowed: hits.add(r)
        if not hits: return None
        if len(hits)!=1: raise ValueError('ambiguous record')
        return hits.pop()

    def worker_ok(self,m,p,q):
        # At most one current destination sector in scratch. Test both
        # possible frontiers around every boundary crossing the worker.
        n,check=self.worker
        x=q+256
        for a,b in zip(self.edges,self.edges[1:]):
            if a>x+n or b<x: continue
            i,j=max(0,a-x),min(n,b-x)
            src=m[p+256+j:p+256+n]
            prefix=m[x:x+i]
            for mid in (m[x+i:x+j],m[self.u+x+i-a:self.u+x+j-a],
                        m[p+256+i:p+256+j]):
                if crc32(prefix+mid+src)==check or crc32(prefix+mid+m[x+j:x+n])==check: return True
        return False

    def suffixes(self,m,d,n):
        # Known packed prefix ends at d, perhaps inside a live envelope.
        # Derive remaining bytes k from its size. A split size field needs
        # a search for the surviving original header instead.
        i=0
        while i+8<=d:
            if m[i:i+4]!=MAGIC: return
            size=num(m[i+4:i+8])
            if size<152 or size%2 or i+size>n: return
            if i+size>d: break
            i+=size
        if i<d and i+8>d:
            for start in positions(m,MAGIC,i):
                if m[start:start+d-i]!=m[i:d]: continue
                rest=pack(m,start)
                if rest is not None and len(rest)==n-i: yield rest[d-i:]
            return
        k=i+size-d if i<d else 0
        if not k:
            starts=positions(m,MAGIC,d)
        elif i+k+(d-i)==n:
            # Last retained applet may be followed only by removed objects.
            starts=(z+pad for z in positions(m,FOOT,max(d-6,0)) for pad in (4,6))
        else:
            starts=positions(m,MAGIC,d+k)
        for after in starts:
            if after-k<d or after>len(m): continue
            if k and m[after-4:after]!=FOOT and m[after-6:after-2]!=FOOT: continue
            rest=pack(m,after)
            if rest is not None and len(rest)+k==n-d:
                yield m[after-k:after]+rest

    def resume(self,flash):
        # Return the next whole-sector operation, reconstructed after reset.
        r=self.find(flash)
        if not r: return ('idle',)
        p,q,n=fields(r)
        assert self.worker_ok(flash,p,q)
        a=self.slot(q)
        u=self.u
        data,spare=flash[:u],flash[u:]
        def checked(out):
            if len(out)!=n: return
            for off in SLOTS:
                pos=q+off
                out=put(out,pos,FF*N)
            if crc32(out)!=num(r[12:16]) or pack(out)!=out: return
            h=parse(out,q)
            if not h or h[2]!=FM: return
            return out.ljust(u,FF)
        # Retirement may target an earlier sector, even when the old
        # suffix is gone. Check the whole packed chain with that one repair.
        k=bisect_right(self.edges,a)
        low,high=self.edges[k-1:k+1]
        restored=put(data,low,spare[:high-low])
        if restored[a:a+N]==r:
            canonical=checked(restored[:n])
            if canonical and restored==put(canonical,a,r) and data!=canonical:
                return ('retire',low,canonical[low:high])
        # Try longest prefix first. A staged sector may stand in for a
        # completely unreadable destination. Never trust a magic match alone.
        for idx in reversed(range(len(self.edges))):
            d=self.edges[idx]
            l=self.edges[idx-1] if idx else 0
            for staged in range(1+bool(idx)):
                prefix=data[:l]+spare[:d-l] if staged else data[:d]
                if d>=n:
                    tails=(b'',) if prefix[n:]==FF*(d-n) else ()
                else:
                    tails=self.suffixes(prefix+data[d:],d,n)
                for tail in tails:
                    goal=checked(prefix[:n]+tail)
                    if goal is None: continue
                    active=put(goal,a,r)
                    if prefix!=active[:d] and not (d==u and prefix==goal): continue
                    if staged:
                        if d==u and prefix==goal: continue
                        return ('restore',l,spare[:d-l])
                    if d<u:
                        h=self.edges[idx+1]
                        return ('stage',u,active[d:h].ljust(self.s,FF))
                    if data==goal:
                        return ('cleanup',u,self.blank)
                    # Retire by staging the complete sector WITH its active
                    # descriptor. It can reconstruct both itself and the
                    # canonical header with the two FF windows restored.
                    k=bisect_right(self.edges,a)
                    lo,hi=self.edges[k-1:k+1]
                    saved=active[lo:hi].ljust(self.s,FF)
                    if spare!=saved: return ('save-final',u,saved)
                    return ('retire',lo,goal[lo:hi])
        # No guess based solely on finding an apparent applet signature.
        raise ValueError('no verified stream')

def case(sizes,w,items,worker,deep=True):
    device=Device(sizes,w,worker)
    raw=goal=b''
    for idx,(length,kind) in enumerate(items):
        s=bytearray(rng.randbytes(length))
        s[:8]=MAGIC+be(length)
        s[16]=254 if kind in ('dead','archive','removed') else 255
        s[20:22]=be(FM if kind in ('fm','old') else 0xf100 if kind in ('archive','removed') else 100+idx,2)
        if kind=='old': s[16]=254
        s[31]=127 if kind=='removed' else 255
        if kind=='fm':
            p,q=len(raw),len(goal)
            for off in SLOTS: s[off:off+N]=FF*N
            assert len(worker)+262<=length
            s[256:256+len(worker)]=worker
        if idx%2: s[-6:-2]=FOOT
        else: s[-4:]=FOOT
        raw+=s
        if kind not in ('dead','removed','old'): goal+=s
    exercise(device,raw,goal,p,q,deep)

def exercise(device,raw,goal,p,q,deep):
    sizes,w=device.edges[1:],device.w
    assert pack(raw)==goal and len(raw)<=device.u
    r=device.record(p,q,goal)
    initial=raw.ljust(device.u+device.s,FF)
    at=device.slot(p)
    for i in range(0,20,w):
        assert device.resume(put(initial,at,r[:i]+rng.randbytes(w)))==('idle',)
    for x in (1,255,256**w-1):
        assert device.resume(put(initial,at,r[:20]+be(x,w)))==('idle',)
    # Every torn publication unit is either exact zero or uncommitted.
    stats['precommit probes']+=20//w+3
    start=put(initial,at,r)
    final=goal.ljust(device.u+device.s,FF)
    # Restart from physical bytes at each edge. A retry is allowed to
    # select a different valid frontier but must converge to the same bytes.
    covered=set()
    def walk(m,depth):
        for _ in range(8*len(sizes)+12):
            cmd=device.resume(m)
            if cmd==('idle',):
                assert m[:device.u]==final[:device.u]
                if m!=final:
                    # A cut can erase the last descriptor before cleanup
                    # finishes. The owner must re-erase before the next use.
                    stats['idle with dirty scratch']+=1
                    assert device.resume(put(m,device.u,device.blank))==('idle',)
                return
            op,lo,image=cmd
            stats[op]+=1
            old=m[lo:lo+len(image)]
            if depth:
                stats['cut edges in recovery' if deep and depth==1 else 'primary cut edges']+=3
                for damage in (FF*len(image),rng.randbytes(len(image)),
                               old[:len(old)//2]+FF*(len(old)-len(old)//2)):
                    walk(put(m,lo,damage),depth-1)
                key=(depth,op,lo,crc32(image))
                exhaustive = deep and key not in covered
                covered.add(key)
                cuts=range(0,len(image),w) if exhaustive else (rng.randrange(0,len(image),w),)
                stats['cut edges in recovery' if deep and depth==1 else 'primary cut edges']+=len(cuts)
                for i in cuts:
                    damage=image[:i]+rng.randbytes(w)+FF*(len(image)-i-w)
                    walk(put(m,lo,damage),depth-1 if depth==1 or i==0 else 0)
            m=put(m,lo,image)
        raise ValueError('loop')
    walk(start,2 if deep else 1)
    stats['layouts']+=1

if __name__=='__main__':
    worker=rng.randbytes(72)
    for items in [[(152,'dead'),(400,'fm'),(256,'live')],
                  [(400,'fm'),(152,'dead'),(640,'live')],
                  [(460,'live'),(152,'dead'),(400,'fm'),(412,'archive')]]:
        case([512]*3,2,items,worker)

    case([384,512,512],1,[(154,'dead'),(400,'fm'),(640,'archive')],worker)
    case([512]*3,2,[(210,'live'),(160,'old'),(400,'fm'),(612,'archive')],worker)
    print('deep',stats,flush=True)
    for i in range(800):
        sizes=[384]+[512]*5
        items=[(rng.randrange(76,420)*2,rng.choice(['live','removed','archive','dead'])) for _ in range(4)]
        items += [(rng.randrange(76,159)*2,'old'),(380,'fm')]
        rng.shuffle(items)
        if sum(n for n,k in items)<=sum(sizes):
            case(sizes,1+i%2,items,rng.randbytes(80),False)
    print('mixed',stats,flush=True)
    for split in range(2,152,2):
        for lead in (False,True):
            items=[(512-split,'live'),(152,'dead'),(400,'fm'),(900,'archive')]
            if lead: items[0],items[1]=items[1],items[0]
            if not lead: items[0]=(512-split-152,'live')
            case([512]*4,1+int(lead),items,worker,False)
    print('split header',stats,flush=True)
    K=1024
    for sizes,w,f,wl in [([96*K]+[128*K]*4,1,57180,6198),([64*K]*5,2,57378,6394)]:
        for offset in (48,110,258,3000):
            gap=154
            q=sizes[0]-offset
            for prefix in ([(q,'live'),(gap,'dead')],[(q-gap,'live'),(gap,'dead')]):
                items=prefix+[(f,'fm'),(192,'removed'),(70*K,'archive')]
                case(sizes,w,items,rng.randbytes(wl),False)
        print('real sector sizes',sizes[0],stats,flush=True)

    case([64*K]*56,2,[(54*65536-3050,'live'),(152,'dead'),
                      (57378,'fm'),(63000,'archive')],rng.randbytes(6394),False)
    print('full Neo, cumulative',stats,flush=True)
