"""Run the production Dwn4 locator with an inaccessible page after flash."""

from pathlib import Path
import runpy, struct, subprocess, tempfile, zlib

here = Path(__file__).resolve().parent
env = runpy.run_path(str(here / 'check-downward-locator.py'))
loader = 'downward-family.S'
# Independent scan windows. Native discovery and scratch selection are
# tested through FirmwareDiscover and BootstrapWorkspaceFind separately.
# In particular, 0x5f0000 is a loader window, not a discovered Neo layout:
# shrinking the native pool can make two SmallROM handoffs admissible.
cases = [(1, 0x408000, 0x4c0000), (2, 0x408000, 0x5c0000),
         (2, 0x470000, 0x800000), (2, 0x470000, 0x600000),
         (2, 0x470000, 0x5f0000)]
driver=r'''
#include <stdio.h>
#include <stdint.h>
#include <sys/mman.h>
#include <string.h>
extern int grid(const unsigned char *,unsigned char *,const void **);
uint32_t InstalledBounds[3];
int main(void){
    unsigned char ram[8192];
    while(fread(InstalledBounds,12,1,stdin)==1){
        unsigned n=InstalledBounds[1]-InstalledBounds[0];
        unsigned char *flash=mmap(0,n+4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(flash==MAP_FAILED || mprotect(flash+n,4096,PROT_NONE))return 1;
        const void *record=0;
        if(grid(flash,ram,&record)!=0)return 2;
        if(fread(flash+n-128,80,1,stdin)!=1)return 3;
        memcpy(flash+n-2,"OK",2);
        if(grid(flash,ram,&record)!=1 || record!=flash+n-128 || memcmp(ram,"OK",2))return 4;
        InstalledBounds[2]^=1;
        if(grid(flash,ram,&record)!=-1)return 5;
        munmap(flash,n+4096);
        for(unsigned i=0; i<6; ++i){
            if(fread(InstalledBounds,12,1,stdin)!=1)return 6;
            if(grid(flash,ram,&record)!=-1)return 7;
        }
    }
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp)
    (folder/'driver.c').write_text(driver)
    for width in (1,2):
        cc=env['tools']/'m68k-elf-gcc'
        subprocess.run([cc,*[x for x in env['flags'] if x!='-mpcrel'],'-DHOST_TEST',
            '-DDWN4_AUTO','-DNEO' if width==2 else '-DAS','-c',here/loader,'-o','audit.o'],cwd=folder,check=True)
        subprocess.run(['m68k-linux-gnu-gcc','-static','-Wl,-z,noexecstack','driver.c','audit.o','-o','test'],cwd=folder,check=True)
        payload=b''
        for w,start,end in cases:
            if width!=w:continue
            bounds = struct.pack('>II', start, end)
            blob = bounds + struct.pack('>I', zlib.crc32(bounds))
            n=end-start
            rec=bytearray(80)
            rec[:4]=b'Dwn4'
            struct.pack_into('>4IH',rec,20,n-2,0,0,zlib.crc32(b'OK'),2)
            struct.pack_into('>I',rec,56,n-128)
            struct.pack_into('>IH',rec,74,zlib.crc32(rec[:74]),255 if w==1 else 0)
            payload+=blob+rec
            # Correct CRC, invalid geometry. No mapped flash remains here.
            limit=0x500000 if width==1 else 0x800000
            for a,b in [(start,start),(0x400000,end),(start,limit+128),(start,end-2),
                        (end,start),(0xffffff80,end)]:
                invalid=struct.pack('>II',a,b)
                payload+=invalid+struct.pack('>I',zlib.crc32(invalid))
        subprocess.run(['qemu-m68k','./test'],input=payload,cwd=folder,check=True)
print('PASS five scan ranges, guard pages, final site, CRC and geometry refusal')
