"""Exercise the independent Dwn4 loader in QEMU. No device access."""
from pathlib import Path
from struct import pack
from bisect import bisect_right
from zlib import crc32
import runpy, subprocess, tempfile, sys

here=Path(__file__).resolve().parent
env=runpy.run_path(str(here/'check-downward-locator.py'))
root,tools=env['root'],env['tools']
driver=env['driver'].replace('locate','grid').replace('uint32_t,uint32_t,','').replace('ram,data[1],data[2],','ram,')
put=env['m']['put']
def slot(x):
    return (x+256+127)&~127

def record(dev,p,q,goal,worker,sample=False):
    def index(x):
        return bisect_right(dev.edges,x)-1
    def staged(x):
        return dev.u+x-dev.edges[index(x)]
    a,b=slot(p),slot(q)
    sites=[a,b,staged(a),staged(b)]
    h=pack('>4s4I',b'Dwn4',p,q,len(goal),crc32(goal))
    x=q+464
    cut=min(len(worker),dev.edges[index(x)+1]-x)
    for i,j in [(0,cut),(cut,len(worker))]:
        h+=pack('>4IH',p+464+i,x+i,staged(x+i),crc32(worker[i:j]),j-i)
    check=crc32(b''.join(goal[i:i+2] for i in range(0,len(goal),4096)))&32767 if sample else 0
    h+=pack('>4IH',*sites,check)
    assert len(h)==74
    return h+pack('>IH',crc32(h),255 if dev.w==1 else 0)

def run(folder,platform,sizes,w):
    obj=folder/'grid.o'
    if '--family-asm' in sys.argv:
        source=['-DHOST_TEST',here/'downward-family.S']
    elif '--audit' in sys.argv:
        source=['-DHOST_TEST','-DDWN4_NEO_315_4M' if platform=='NEO' else '-DDWN4_AS3000_301_1M',here/'downward-audit.c']
    elif '--small' in sys.argv:
        source=['-DHOST_TEST',here/'downward-small.S']
    else:
        source=[here/'downward-grid.c']
    subprocess.run([tools/'m68k-elf-gcc','-D'+platform,*env['flags'],*(['-DBIT_LOOP'] if '--bits' in sys.argv else []),'-c',*source,'-o',obj],check=True)
    subprocess.run(['m68k-linux-gnu-gcc','-static','-Wl,-z,noexecstack',folder/'driver.c',obj,'-o',folder/'test'],check=True)
    build=root/'applets/FileManager/build'/('as3000' if w==1 else 'neo')
    binary=(build/'DwnWorker.bin').read_bytes()
    count=0
    with subprocess.Popen(['qemu-m68k',folder/'test'],stdin=subprocess.PIPE) as proc:
        def send(img,result):
            nonlocal count
            assert len(img)==dev.u+dev.s
            proc.stdin.write(pack('>4I',len(img),len(worker),0,result&0xffffffff)+img+worker)
            count+=1
        for k,off in enumerate([2,128,256,258,382,384,464,466,512,3000,7100,7800,16000]):
            worker=[binary,binary[:5234],binary.ljust(7168,b'!')][k%3]
            dev=env['m']['Device'](sizes,w,worker)
            q=dev.edges[1+k%2]-off
            p=q+[0,152,300,65536][k%4]
            fm=bytearray((build/('FileManager-AS3000.OS3KApp' if w==1 else 'FileManager-Neo.OS3KApp')).read_bytes())
            fm[256:464]=b'\xff'*208
            fm[464:464+len(worker)]=worker
            goal=bytes(q)+fm
            r=record(dev,p,q,goal,worker)
            data=(bytes(p)+fm).ljust(dev.u,b'\xff')
            active=put(goal,slot(q),r).ljust(dev.u,b'\xff')
            send(data+dev.blank,0)
            send(put(data,slot(p),r[:78])+dev.blank,0)
            send(put(data,0,r)+dev.blank,0)
            data=put(data,slot(p),r)
            send(data+dev.blank,1)
            for lo,hi in zip(dev.edges,dev.edges[1:]):
                if lo>=len(goal):break
                scratch=active[lo:hi].ljust(dev.s,b'\xff')
                send(data+scratch,1)
                send(put(data,lo,b'\x55'*(hi-lo))+scratch,1)
                data=put(data,lo,active[lo:hi])
                send(data+scratch,1)
            i=bisect_right(dev.edges,slot(q))
            lo,hi=dev.edges[i-1:i+1]
            scratch=active[lo:hi].ljust(dev.s,b'\xff')
            send(put(active,lo,bytes(hi-lo))+scratch,1)
            clean=goal.ljust(dev.u,b'\xff')
            send(clean+scratch,1)
            send(clean+dev.blank,0)
            send(put(active,q+464,bytes(len(worker)))+dev.blank,-1)
            def changed(at,value):
                h=put(r[:74],at,value)
                return h+pack('>I',crc32(h))+r[78:]
            # Re-seal malformed fields so the loader reaches the bounds checks.
            for wrong in [0,1,7169,7170,65534]:
                send(put(active,slot(q),changed(36,pack('>H',wrong)))+dev.blank,-1)
            for wrong in [1,7168,65534]:
                send(put(active,slot(q),changed(54,pack('>H',wrong)))+dev.blank,-1)
            send(put(active,slot(q),changed(20,pack('>I',dev.u+dev.s-1)))+dev.blank,-1)
            # Prove the last site is scanned and the last source may end
            # exactly at the end of the exclusive scratch sector.
            end=dev.u+dev.s
            final=bytearray(r)
            final[20:38]=pack('>4IH',0,0,end-2,crc32(worker[:2]),2)
            final[38:56]=pack('>4IH',q+466,0,0,crc32(worker[2:]),len(worker)-2)
            final[56:72]=pack('>4I',1,2,3,end-128)
            final[74:78]=pack('>I',crc32(final[:74]))
            send(put(clean+dev.blank,end-128,final)[:-2]+worker[:2],1)
            send(put(active,slot(q),changed(20,b'\xff'*4))+dev.blank,-1)
            send(active+put(scratch,slot(q)-lo,changed(72,b'\0\1')),-1)
        proc.stdin.close()
        assert proc.wait()==0
    print('PASS',platform,count,'images',flush=True)
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as t:
        folder=Path(t)
        (folder/'driver.c').write_text(driver)
        run(folder,'AS',[98304]+[131072]*4,1)
        run(folder,'NEO',[65536]*56,2)
