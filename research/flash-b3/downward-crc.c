/* Fixed workspace. All addresses are offsets into one immutable flash
 * snapshot. Throw away the entire cache before any program or erase. */
#include <stdint.h>
typedef uint32_t D;
typedef uint8_t U;
enum {BLOCK=65536, PAGES=64};
typedef struct {
    D table[256];
#ifdef SAMPLE
    D bytes,crc,logical;
    int sampling;
#else
    D full[PAGES],present[2],shift,bytes,joins,crc;
    D recent[12][3],cursor,powers[20];
#endif
} Cache;
static D step(D x){return (x>>1)^((0-(x&1))&0xedb88320u);}
#ifndef SAMPLE
static D multiply(D a,D b){
    D result=0;
    for(int i=0;i<32;i++){
        if(a&0x80000000u)result^=b;
        a<<=1;
        b=step(b);
    }
    return result;
}
#endif
void init(Cache* c){
    for(D i=0;i<256;i++){
        D x=i;
        for(unsigned j=0;j<8;j++)x=step(x);
        c->table[i]=x;
    }
#ifdef SAMPLE
    c->bytes=0;
#else
    D power=0x40000000u;
    for(int i=0;i<20;i++){c->powers[i]=power;power=multiply(power,power);}
    c->cursor=0;for(int i=0;i<12;i++)c->recent[i][0]=c->recent[i][1]=0;
    c->shift=c->powers[19];
    c->present[0]=c->present[1]=c->bytes=c->joins=c->crc=0;
#endif
}
static D feed(Cache* c,const U *p,D n,D crc){
    c->bytes+=n;
    crc=~crc;
#if defined(__m68k__) && defined(FAST_CRC)
    /* Each call stays inside a 64 KiB page. DBRA counts groups of four. */
    if(n>=4){
        D groups=(n>>2)-1,idx,tmp;
        __asm__ volatile(
            "moveq #0,%[idx]\n"
            "1: .rept 4\n"
            "move.b (%[p])+,%[idx]\n"
            "eor.b %[v],%[idx]\n"
            "add.w %[idx],%[idx]\n"
            "add.w %[idx],%[idx]\n"
            "lsr.l #8,%[v]\n"
            "move.l (%[t],%[idx].w),%[tmp]\n"
            "eor.l %[tmp],%[v]\n"
            "moveq #0,%[idx]\n"
            ".endr\n"
            "dbra %[g],1b"
            : [v] "+&d"(crc),[p] "+&a"(p),[g] "+&d"(groups),
              [idx] "=&d"(idx),[tmp] "=&d"(tmp)
            : [t] "a"(c->table) : "memory","cc");
        n&=3;
    }
#endif
    while(n--)crc=(crc>>8)^c->table[(U)(crc^*p++)];
    return ~crc;
}
#ifdef SAMPLE
/* Only a rejection filter. A matching sample always needs the full CRC.
 * Spans are even-sized and contiguous in logical address order. */
static void span(Cache *c,const U *flash,D pos,D n){
    if(c->sampling){
        D v=~c->crc;
        for(D i=(-c->logical)&4095;i<n;i+=4096){
            for(D j=0;j<2;j++){
                U b=flash?flash[pos+i+j]:255;
                v=(v>>8)^c->table[(U)(v^b)];
            }
        }
        c->crc=~v;c->logical+=n;
    }else if(!flash){
        D v=~c->crc;
        while(n--)v=(v>>8)^c->table[(U)~v];
        c->crc=~v;
    }else while(n){
        D part=n>BLOCK?BLOCK:n;
        c->crc=feed(c,flash+pos,part,c->crc);
        pos+=part;n-=part;
    }
}
static void blank(Cache *c,D n){span(c,0,0,n);}
#else
static D advance(Cache *c,D value,D n){
    for(int j=3;n;j++,n>>=1)if(n&1)value=multiply(c->powers[j],value);
    return value;
}
static D page(Cache *c,const U *flash,D index){
    D mask=1u<<(index&31);
    if(!(c->present[index/32]&mask)){
        c->full[index]=feed(c,flash+index*BLOCK,BLOCK,0);
        c->present[index/32]|=mask;
    }
    return c->full[index];
}
void span(Cache *c,const U *flash,D pos,D n){
    while(n){
        D size=BLOCK-(pos&(BLOCK-1));
        if(size>n)size=n;
        if(size==BLOCK && pos/BLOCK<PAGES){
            c->crc=multiply(c->shift,c->crc)^page(c,flash,pos/BLOCK);c->joins++;
        }else if(size<128)c->crc=feed(c,flash+pos,size,c->crc);
        else{
            unsigned i=0;
            while(i<12 && (c->recent[i][0]!=pos || c->recent[i][1]!=size))i++;
            if(i==12){
                i=c->cursor++;
                if(c->cursor==12)c->cursor=0;
                D offset=pos&(BLOCK-1),v;
                if(size+offset==BLOCK && offset<2048 && pos/BLOCK<PAGES){
                    /* Remove a short prefix algebraically from a cached page. */
                    D prefix=feed(c,flash+pos-offset,offset,0);
                    v=page(c,flash,pos/BLOCK)^advance(c,prefix,size);
                }else v=feed(c,flash+pos,size,0);
                c->recent[i][0]=pos;c->recent[i][1]=size;c->recent[i][2]=v;
            }
            c->crc=advance(c,c->crc,size)^c->recent[i][2];c->joins++;
        }
        pos+=size;n-=size;
    }
}
void blank(Cache *c,D n){
    D crc=~c->crc;
    while(n--)crc=(crc>>8)^c->table[(U)~crc];
    c->crc=~crc;
}
#endif
