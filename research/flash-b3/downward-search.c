/* Read-only streamed frontier search. Input is a validated active Dwn4
 * descriptor and immutable flash. A separate finalization check precedes it.
 * Returns a candidate only, never authorization to erase. Native admission,
 * archive parsing and catalog validation are separate firmware gates. */
#include "downward-crc.c"
#define MAGIC 0xc0ffeeadu
#define FOOT 0xcafefeedu
typedef uint16_t W;
static D read4(const U *b){
#ifdef __m68k__
    return *(const D*)b;
#else
    return (D)b[0]<<24|(D)b[1]<<16|(D)b[2]<<8|b[3];
#endif
}
#ifdef GRID
enum {MAX_HITS=48};
#else
enum {MAX_HITS=64};
#endif
typedef struct {
    Cache crc;
    const U *f;
    D u,n,q,want,used,d,l,saved,filled,tries;
    D hits[MAX_HITS],count;
    D jump,rest;
#ifdef SAMPLE
    D sample;
#endif
} Search;
static U get(Search *s,D i){
    return s->f[s->saved && i>=s->l && i<s->d?s->u+i-s->l:i];
}
static D field(Search *s,D i){
    return (D)get(s,i)<<24|(D)get(s,i+1)<<16|(D)get(s,i+2)<<8|get(s,i+3);
}
static int footer(Search *s,D i){
    return i>=6 && (field(s,i-4)==FOOT || field(s,i-6)==FOOT);
}
static void add(Search *s,D x,D len){
    D end=s->filled+len;
#ifdef GRID
    for(D j=256;j<464;j+=208){
        D a=s->q+j,b=a+208;
#else
    for(D j=38;j<=100;j+=62){
        D a=s->q+j,b=a+22;
#endif
        if(a>=end || b<=s->filled)continue;
        if(a>s->filled){
            span(&s->crc,s->f,x,a-s->filled);
            x+=a-s->filled;s->filled=a;
        }
        if(b>end)b=end;
        blank(&s->crc,b-s->filled);
        x+=b-s->filled;s->filled=b;
    }
    span(&s->crc,s->f,x,end-s->filled);
    s->filled=end;
}
static int candidate(Search *s,D k,D after){
    D d=s->d;
    if(after<d+k || after>s->u)return 0;
    if(k && !footer(s,after))return 0;
#ifdef SAMPLE
    for(unsigned pass=0;pass<3;pass++){
        s->crc.sampling=pass==1;
        s->crc.logical=0;
#else
    for(unsigned pass=0;pass<2;pass++){
#endif
        D at=after,total=d+k;
        if(pass){
#ifdef SAMPLE
            if(pass==2)
#endif
                s->tries++;
            s->filled=s->crc.crc=0;
            D low=s->saved?s->l:d;
            add(s,0,low);
            if(low<d)add(s,s->u,d-low);
            if(k)add(s,after-k,k);
        }
        D start=at;
        while(at<s->used){
            /* An abandoned append has no signature. The exact size and
             * CRC must already account for every live output byte. */
            if(s->u-at<140 || read4(s->f+at)!=MAGIC){
                if(total==s->n)break;
                return 0;
            }
            D len=read4(s->f+at+4);
            if(len<140 || len%2 || len>s->u-at || !footer(s,at+len))return 0;
            const U *h=s->f+at;
            if(h[16]!=254 && h[16]!=255)return 0;
            int live=h[20]==241 && !h[21]?h[31]==255:h[16]==255;
            if(live){
                if(len>s->n-total)return 0;
                total+=len;
            }else{
                if(pass && at>start)add(s,start,at-start);
                start=at+len;
            }
            at+=len;
        }
        if(total!=s->n)return 0;
        if(pass && at>start)add(s,start,at-start);
#ifdef SAMPLE
        if(pass==1 && (s->crc.crc&32767)!=s->sample)return 0;
#endif
    }
    if(s->crc.crc!=s->want)return 0;
    s->jump=k;s->rest=after;
    return 1;
}
static int attempt(Search *s){
    D d=s->d,i=0;
    while(i+8<=d){
        if(field(s,i)!=MAGIC)return 0;
        D n=field(s,i+4);
        if(n<140 || n%2 || n>s->n-i)return 0;
        if(i+n>d)break;
        if(!footer(s,i+n))return 0;
        i+=n;
    }
    D k=0;
    int split=i<d && i+8>d;
    if(i<d && !split)k=field(s,i+4)-(d-i);
    /* A partial final footer can straddle the frontier itself. */
    if(k && d+k==s->n && k<6 && candidate(s,k,d+k))return 1;
    if(split && field(s,i)==MAGIC){
        D n=field(s,i+4);
        if(n>=140 && !(n&1) && n<=s->n-i && candidate(s,n-(d-i),i+n))return 1;
    }
    /* Overflow falls back to an even-address scan rather than skipping
     * candidates. Extra payload signatures affect runtime, never ordering. */
    D next=d;
    for(D j=0;;j++){
        D a;
        if(j<s->count && j<MAX_HITS){
            a=s->hits[j];
            if(a>=d)next=a+2;
        }else{
            if(s->count<=MAX_HITS || next+4>s->u)break;
            a=next;next+=2;
        }
        if(a<d)continue;
        D tag=read4(s->f+a);
        if(split){
            if(tag!=MAGIC || s->u-a<8)continue;
            D n=read4(s->f+a+4);
            if(n<140 || n%2 || n>s->n-i || n>s->u-a)continue;
            if(candidate(s,n-(d-i),a+n))return 1;
        }else if(k && d+k==s->n){
            if(tag==FOOT && (candidate(s,k,a+4)||candidate(s,k,a+6)))return 1;
        }else if(tag==MAGIC && candidate(s,k,a))return 1;
    }
    return 0;
}
int searchBounded(Search *s,const U *flash,D u,D first,D unit,D n,D q,D want,D limit){
    if(!n || n>u || ((n|u|q|first|unit)&1) || n<140 || q>n-140 ||
       !unit || !first || first>u || first>unit || u>0x400000)return -1;
    s->f=flash;s->u=u;s->q=q;s->n=n;s->want=want;
    if(limit>u || limit<n)return -1;
    s->used=limit;s->count=s->tries=0;
    init(&s->crc);
    while(s->used && flash[s->used-1]==255)s->used--;
    for(D i=0;i+4<=limit;i+=2){
#ifdef __m68k__
        W hi=*(const W*)(flash+i);
        if(hi!=0xc0ff && hi!=0xcafe)continue;
#endif
        D tag=read4(flash+i);
        if(tag==MAGIC || tag==FOOT){
            if(s->count==MAX_HITS){s->count++;break;}
            s->hits[s->count++]=i;
        }
    }
    /* Boundary after the packed end is handled by the final-image path.
     * Include the last partial sector by testing its exact logical end. */
    for(D d=u;;){
        if(d!=first && d<unit)return -1;
        D l=d==first?0:d-unit;
        if(l<n){
            s->d=d<n?d:n;s->l=l;
            for(s->saved=0;s->saved<2;s->saved++){
                if(d>=n){
                    D a=n;
                    for(;a<d && flash[s->saved?u+a-l:a]==255;a++){}
                    if(a==d && candidate(s,0,u))return 1;
                }else if(attempt(s))return 1;
            }
        }
        if(!l)break;
        if(l<first || l>=d)return -1;
        d=l;
    }
    s->saved=s->d=s->l=0;
    return candidate(s,0,0);
}

int search(Search *s,const U *flash,D u,D first,D unit,D n,D q,D want){
    return searchBounded(s,flash,u,first,unit,n,q,want,u);
}
