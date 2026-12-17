/* Research only. Platform-specific immutable locator, fixed worker ABI.
 * Reads even addresses. The caller supplies the trusted worker CRC and size.
 * No writes to NOR. Runs before native header traversal. */
#include <stdint.h>
typedef uint8_t U;
typedef uint16_t W;
typedef uint32_t D;
#ifdef NEO
enum { FIRST=65536, SECTOR=65536, LIMIT=56*65536, BASE=0x470000, RAM=0x80000 };
#else
enum { FIRST=98304, SECTOR=131072, LIMIT=FIRST+4*SECTOR, BASE=0x408000, RAM=0x40000 };
#endif
#define WORD(p) (*(const W*)(p))
#define LONG(p) (*(const D*)(p))
static D crc(const U *p,D n){
    D c=~0u;
    while(n--){
        c^=*p++;
        for(int i=0;i<8;i++) c=(c>>1)^((0-(c&1))&0xedb88320u);
    }
    return ~c;
}
static D sector(D x){return x<FIRST?0:FIRST+((x-FIRST)&~(SECTOR-1u));}
static D slot(D x){
    return x+(sector(x+38)==sector(x+59)?38:100);
}
static int valid(D at,D x){
    D a=slot(x);
    return at==a || at==LIMIT+(a-sector(a));
}
int locate(const U* flash,U* ram,D size,D trusted,const U **chosen){
    const U *record=0;
    D p=0,q=0;
    if(!size || size>7168 || (size&1))return -1;
    for(const U *h=flash;h<=flash+LIMIT+SECTOR-22;h+=2){
        if(WORD(h)!=0x4477 || WORD(h+2)!=0x6e33 ||
#ifdef NEO
           WORD(h+20)!=0 ||
#else
           WORD(h+20)!=255 ||
#endif
           crc(h,16)!=LONG(h+16))continue;
        D x=LONG(h+4),y=LONG(h+8);
        D src=(x&0x7fffffffu)>>9,dst=((x<<12)|(y>>20))&0x3ffffe,end=(y<<1)&0x3ffffe;
        src&=~1u;
        if(end>LIMIT || dst>src || src>LIMIT-size-256 || dst+256+size>end ||
           (!valid(h-flash,src)&&!valid(h-flash,dst)))continue;
        if(record && (LONG(record+4)!=x || LONG(record+12)!=LONG(h+12) ||
                      LONG(record+8)!=y))return -1;
        p=src;q=dst;record=h;
    }
    if(!record)return 0;
    *chosen=record;
    p+=256;q+=256;
    /* The worker crosses at most one destination boundary. Each side
     * comes from the new address, scratch or the old address. */
    D b=sector(q);b=b?b+SECTOR:FIRST;
    D left=b-q<size?b-q:size;
    const U *first[]={flash+q,flash+p,flash+LIMIT+(q-sector(q))};
    const U *last[]={flash+q+left,flash+p+left,flash+LIMIT};
    for(unsigned i=0;i<3;i++){
        for(D z=0;z<left;z++)ram[z]=first[i][z];
        for(unsigned j=0;j<(left==size?1u:3u);j++){
            if(i==2 && j==2)continue;
            for(D z=left;z<size;z++)ram[z]=last[j][z-left];
            if(crc(ram,size)==trusted)return 1;
        }
    }
    return -1;
}
#ifdef BOOT_TEST
int RecoveryBootstrapCheck(const D *cfg){
    U *ram=(U*)(RAM-8192);
    const U *record=0;
    D sp;
    __asm__ volatile("move.l %%sp,%0":"=r"(sp));
    if(sp>RAM || (D)ram+cfg[3]+1024>sp || cfg[3]>7168)return -1;
    *(volatile D*)(RAM-0x2800+0x290)=0x424f4f54;
    int result=locate((const U*)BASE,ram,cfg[3],cfg[4],&record);
    if(result<=0)return result;
    return ((int (*)(const U*))ram)(record);
}
#endif
