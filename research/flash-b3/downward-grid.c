/* Dwn4 research loader. No applet parsing, erase geometry or NOR writes.
 * First 128-aligned address in a 208-byte FF window at FM+256.
 * Trusted applet storage is required. CRC detects damage, not forgery. */
#include <stdint.h>
typedef uint8_t U;
typedef uint16_t W;
typedef uint32_t D;
#ifdef NEO
enum { END=0x390000, COMMIT=0 };
#else
enum { END=0xb8000, COMMIT=255 };
#endif
typedef struct { D src[3],crc; W bytes; } Part;
typedef struct {
    D tag,old,dest,end,image;
    Part part[2];
    D sites[4];
    W flags;
    D check;
    W commit;
} Record;
_Static_assert(__builtin_offsetof(Record,commit)==78,"68000 word alignment");
#include "downward-loader-crc.h"
int grid(const U *flash,U *ram,const Record **chosen){
    const Record *r=0;
    for(D a=0;a<END;a+=128){
        const Record *h=(const Record*)(flash+a);
        if(h->tag!=0x44776e34 || h->commit!=COMMIT || crc(flash+a,74)!=h->check)continue;
        if(a!=h->sites[0] && a!=h->sites[1] && a!=h->sites[2] && a!=h->sites[3])continue;
        if(r)for(unsigned i=0;i<74;i++)if(((const U*)r)[i]!=flash[a+i])return -1;
        r=h;
    }
    if(!r)return 0;
    *chosen=r;
#ifdef TABLE_BITS
    /* Timing experiment only. The 256-entry version needs a larger stack
       than the installed ABI permits. No table is built on idle boots. */
    D table[1u<<TABLE_BITS];
    for(D i=0;i<(1u<<TABLE_BITS);i++){
        D v=i;
        for(int j=0;j<TABLE_BITS;j++)v=(v>>1)^((0-(v&1))&0xedb88320u);
        table[i]=v;
    }
#endif
    D left=7168;
    for(int i=0;i<2;i++){
        const Part *p=&r->part[i];
        D n=p->bytes;
        if(!n)return i?1:-1;
        if(n>left || (n&1))return -1;
        unsigned j=0;
        for(;j<3;j++){
            D a=p->src[j];
            if(a>END-n)return -1;
            for(D k=0;k<n;k++)ram[k]=flash[a+k];
#ifdef TABLE_BITS
            D sum=~0u;
            for(D k=0;k<n;k++){
                sum^=ram[k];
                for(unsigned b=0;b<8;b+=TABLE_BITS)
                    sum=(sum>>TABLE_BITS)^table[sum&((1u<<TABLE_BITS)-1)];
            }
            if(~sum==p->crc)break;
#else
            if(crc(ram,n)==p->crc)break;
#endif
        }
        if(j==3)return -1;
        ram+=n;
        left-=n;
    }
    return 1;
}
#ifdef BOOT_TEST
#ifdef NEO
enum { BASE=0x470000, RAM=0x80000 };
#else
enum { BASE=0x408000, RAM=0x40000 };
#endif
int RecoveryBootstrapCheck(void){
    U *ram=(U*)(RAM-8192);
    const Record *record=0;
    D sp;
    __asm__ volatile("move.l %%sp,%0":"=r"(sp));
    if(sp>RAM || sp<RAM-1024)return -1;
    *(volatile D*)(RAM-0x2800+0x290)=0x424f4f54;
    int result=grid((const U*)BASE,ram,&record);
    if(result<=0)return result;
    return ((int (*)(const Record*))ram)(record);
}
#endif
