"""Differential check of the stream search. Never runs a physical writer."""
from pathlib import Path
from tempfile import TemporaryDirectory
import sys,runpy,subprocess,ctypes as C
from random import Random
from collections import Counter
here=Path(__file__).resolve().parent
m=runpy.run_path(str(here/'downward-model.py'))
grid='--grid' in sys.argv
sample='--sample' in sys.argv
if grid:
    loader=runpy.run_path(str(here/'check-downward-grid.py'))
put=m['put']
rng=Random(176)
count=Counter()
def test(sizes,items):
    dev=m['Device'](sizes,2,b'W'*72)
    raw=goal=b''
    for j,(size,live) in enumerate(items):
        h=bytearray(rng.randbytes(size))
        h[:8]=m['MAGIC']+m['be'](size)
        h[16]=255 if live else 254
        h[20:22]=m['be'](j+1,2)
        h[-4:]=m['FOOT']
        if live==2:
            q,p=len(goal),len(raw)
            h[20:22]=m['be'](m['FM'],2)
            for off in m['SLOTS']:h[off:off+22]=b'\xff'*22
            if grid:
                h[256:464]=b'\xff'*208
                h[464:536]=b'W'*72
            else:h[256:328]=b'W'*72
        raw+=h
        if live:goal+=h
    slot=loader['slot'] if grid else dev.slot
    rec=loader['record'](dev,p,q,goal,b'W'*72) if grid else dev.record(p,q,goal)
    media=put(raw,slot(p),rec).ljust(dev.u+dev.s,b'\xff')
    expected=put(goal,slot(q),rec).ljust(dev.u,b'\xff')
    reject=m['crc32'](b''.join(goal[i:i+2] for i in range(0,len(goal),4096)))&32767
    for lo,hi in zip(dev.edges,dev.edges[1:]):
        if lo>=len(goal):break
        spare=expected[lo:hi].ljust(dev.s,b'\xff')
        for torn in [False,True]:
            state=media if not torn else put(media[:dev.u]+spare,lo,rng.randbytes(hi-lo))
            result=(C.c_uint32*6)()
            ok=probe(state,dev.u,sizes[0],sizes[1],len(goal),q,m['crc32'](goal),reject,result)
            d,l,saved,k,after,attempts=result
            assert ok==1,(sizes,items,torn,lo,ok)
            vis=state[:l]+state[dev.u:dev.u+d-l] if saved else state[:d]
            tail=state[after-k:after]+m['pack'](state[:dev.u],after)
            data=vis+tail
            if grid:data=put(data,q+256,b'\xff'*208)
            else:
                for off in m['SLOTS']:data=put(data,q+off,b'\xff'*22)
            assert data==goal and (not torn or d>=min(hi,len(goal))), (lo,d,l,saved,k,after)
            count['staged' if torn else 'intact']+=1
        media=put(media[:dev.u]+spare,lo,expected[lo:hi])
    count['layouts']+=1
with TemporaryDirectory() as tmp:
    folder=Path(tmp)
    (folder/'probe.c').write_text('''
#include "downward-search.c"
int probe(const U *f,D u,D first,D unit,D n,D q,D want,D reject,D *out){
    Search s={0};
#ifdef SAMPLE
    s.sample=reject;
#else
    (void)reject;
#endif
    int code=search(&s,f,u,first,unit,n,q,want);
    out[0]=s.d;out[1]=s.l;out[2]=s.saved;out[3]=s.jump;out[4]=s.rest;out[5]=s.tries;
    return code;
}
''')
    subprocess.run(['cc',*(['-DSAMPLE'] if sample else []),*(['-DGRID'] if grid else []),'-O2','-Wall','-Wextra','-Werror','-shared','-fPIC','-I'+str(here),folder/'probe.c','-o',folder/'probe.so'],check=True)
    probe=C.CDLL(str(folder/'probe.so')).probe
    probe.argtypes=[C.c_char_p]+[C.c_uint32]*7+[C.POINTER(C.c_uint32)]
    for i in range(500):
        items=[(rng.randrange(76,300)*2,rng.randrange(2)) for _ in range(4)]+[(152,0),(1154,2)]
        rng.shuffle(items)
        test([384]+[512]*7,items)
    for q in range(362,512,2):
        test([512]*7,[(q,1),(164,0),(1220,2),(930,1)])
    for q in [65536-48,65536-110,65536-3000,65536-2]:
        test([65536]*56,[(q,1),(152,0),(86436,2),(240000,1)])
    test([65536]*56,[(192,1)]*40+[(164,0),(86436,2),(240000,1)])
    if sample:
        # Damage just one unsampled payload byte. The sample and all
        # headers still match, but no reconstruction may be accepted.
        data=bytearray(16000)
        data[:8]=m['MAGIC']+m['be'](len(data))
        data[16]=255
        data[20:22]=m['be'](m['FM'],2)
        data[-4:]=m['FOOT']
        data[256:464]=b'\xff'*208
        for off in m['SLOTS']:data[off:off+22]=b'\xff'*22
        check=m['crc32'](data)
        reject=m['crc32'](b''.join(data[i:i+2] for i in range(0,len(data),4096)))&32767
        data[1001]^=1
        result=(C.c_uint32*6)()
        assert probe(bytes(data).ljust(3*8192,b'\xff'),16384,8192,8192,len(data),0,check,reject,result)==0
        assert result[5]>0
        count['sample match rejected by full CRC']+=1
    print('PASS',count)
