"""Run the pinned 68000 locator against interrupted Dwn3 images in QEMU."""
from pathlib import Path
import runpy,subprocess,tempfile
from struct import pack
here=Path(__file__).resolve().parent
root=here.parents[1]
m=runpy.run_path(str(here/'downward-model.py'))
tools=root/'toolchain/build/install/bin'
flags=['-m68000','-mno-os3k-relax','-mno-sep-data','-mpcrel','-Os','-ffreestanding','-fno-builtin','-fno-pic','-fno-pie','-fomit-frame-pointer','-fno-jump-tables','-Wall','-Wextra','-Werror','-fstack-usage']
driver=r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
extern int locate(const unsigned char *,unsigned char *,uint32_t,uint32_t,const void **);
static unsigned char flash[4194304],ram[8192],worker[8192];
int main(void){
    uint32_t data[4];
    while(fread(data,4,4,stdin)==4){
        const void *h=NULL;
        if(fread(flash,1,data[0],stdin)!=data[0] ||
           fread(worker,1,data[1],stdin)!=data[1]) return 2;
        int code=locate(flash,ram,data[1],data[2],&h);
        if(code!=(int)data[3] || (code==1 && memcmp(ram,worker,data[1])))return 3;
    }
    return 0;
}
'''
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as temp:
        folder=Path(temp)
        (folder/'driver.c').write_text(driver)
        for platform,sizes,w in [('AS',[98304]+[131072]*4,1),('NEO',[65536]*56,2)]:
            obj=folder/'probe.o'
            subprocess.run([tools/'m68k-elf-gcc','-D'+platform,*flags,'-c',here/'downward-locator.c','-o',obj],check=True)
            subprocess.run([tools/'m68k-elf-size',obj],check=True)
            subprocess.run(['m68k-linux-gnu-gcc','-static','-Wl,-z,noexecstack',folder/'driver.c',obj,'-o',folder/'test'],check=True)
            build=root/'applets/FileManager/build'/('as3000' if w==1 else 'neo')
            worker=(build/'DwnWorker.bin').read_bytes()
            dev=m['Device'](sizes,w,worker)
            count=0
            with subprocess.Popen(['qemu-m68k',folder/'test'],stdin=subprocess.PIPE) as proc:
                def send(img,result):
                    global count
                    proc.stdin.write(pack('>4I',len(img),len(worker),m['crc32'](worker),result&0xffffffff)+img+worker)
                    count+=1
                for off in [48,110,258,3000,7000,15000]:
                    q=sizes[0]-off
                    p=q+152
                    fm=bytearray((build/('FileManager-AS3000.OS3KApp' if w==1 else 'FileManager-Neo.OS3KApp')).read_bytes())
                    for pos in m['SLOTS']:fm[pos:pos+22]=b'\xff'*22
                    fm[256:256+len(worker)]=worker
                    old=m['rng'].randbytes(q)
                    goal=old+fm
                    rec=dev.record(p,q,goal)
                    raw=(old+bytes(152)+fm).ljust(dev.u+dev.s,b'\xff')
                    send(raw,0)
                    raw=m['put'](raw,dev.slot(p),rec)
                    active=m['put'](goal,dev.slot(q),rec).ljust(dev.u,b'\xff')
                    send(raw,1)
                    for a,b in zip(dev.edges,dev.edges[1:]):
                        if a>=len(goal):break
                        staged=raw[:dev.u]+active[a:b].ljust(dev.s,b'\xff')
                        send(m['put'](staged,a,b'\x55'*(b-a)),1)
                        raw=m['put'](staged,a,active[a:b])
                    a=dev.slot(q)
                    i=next(i for i in range(len(sizes)) if dev.edges[i+1]>a)
                    lo,hi=dev.edges[i:i+2]
                    # Refuse conflicting operation bits even with valid checksums.
                    repair=rec[:4]+bytes([rec[4]|128])+rec[5:16]
                    repair+=pack(">I",m["crc32"](repair))+rec[20:]
                    send(m["put"](active+dev.blank,dev.u+a-lo,repair),-1)
                    send(m['put'](active,lo,bytes(hi-lo))+active[lo:hi].ljust(dev.s,b'\xff'),1)
                    send(m['put'](active,q+256,bytes(len(worker)))+dev.blank,-1)
                proc.stdin.close()
                assert proc.wait()==0
            print('PASS',platform,count,'images',flush=True)
