/* ROM-only predictive entropy decoder, shared by host verification and m68000.
   Models are prebuilt; no allocator or model construction occurs on the Neo. */
#include <stdint.h>
#include <stddef.h>
#ifdef __m68k__
static uint16_t r16(const uint8_t*p){return *(const uint16_t*)p;}
static uint32_t r32(const uint8_t*p){return *(const uint32_t*)p;}
static uint32_t mul16(uint16_t a,uint16_t b){uint32_t v=a;__asm__("mulu.w %1,%0":"+d"(v):"d"(b));return v;}
#else
static uint16_t r16(const uint8_t*p){return ((uint16_t)p[0]<<8)|p[1];}
static uint32_t r32(const uint8_t*p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static uint32_t mul16(uint16_t a,uint16_t b){return (uint32_t)a*b;}
#endif
static uint32_t bytes32(const uint8_t*p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
typedef struct{const uint8_t*p,*end;uint32_t buffer;unsigned bits,padding;}Bits;
static uint32_t peek(Bits*b,unsigned n){while(b->bits<n){b->buffer<<=8;if(b->p<b->end)b->buffer|=*b->p++;else b->padding+=8;b->bits+=8;}return (b->buffer>>(b->bits-n))&((1u<<n)-1);}
static uint32_t take(Bits*b,unsigned n){uint32_t v;if(!n)return 0;v=peek(b,n);b->bits-=n;return v;}
static void bits_init(Bits*b,const uint8_t*p,unsigned n){b->p=p;b->end=p+n;b->buffer=b->bits=b->padding=0;}
typedef struct{
 const uint8_t *model,*grammar,*mapping;Bits bits;uint32_t remaining;unsigned terminals,pending,error;uint16_t stack[64];
}Base;
static unsigned base_symbol(Base*b){
 const uint8_t*m=b->model;unsigned max=r16(m),n=r16(m+2),i,len;uint32_t v;
 const uint8_t*order=m+4+8*max,*lookup=order+2*n;
 v=r32(lookup+4*peek(&b->bits,8));if(v&31){take(&b->bits,v&31);return v>>5;}
 for(len=9;len<=max;++len){const uint8_t*g=m+4+8*(len-1);uint32_t code=peek(&b->bits,len),first=r32(g);unsigned count=r16(g+6);if(code>=first&&code-first<count){i=r16(g+4)+code-first;take(&b->bits,len);return r16(order+2*i);}}
 b->error=1;return 0;
}
static unsigned base_next(Base*b,unsigned eof){
 unsigned s;
 for(;;){if(b->pending)s=b->stack[--b->pending];else{if(!b->remaining)return eof;--b->remaining;s=base_symbol(b);if(b->error)return eof;}
  if(s<b->terminals)return r16(b->mapping+2*s);
  if(b->pending>61){b->error=2;return eof;}s-=b->terminals;b->stack[b->pending++]=r16(b->grammar+4*s+2);b->stack[b->pending++]=r16(b->grammar+4*s);
 }
}
typedef struct{
 const uint8_t*resource,*model,*source,*dictionary,*cache;uint8_t*out;unsigned outcap,outsize,words,expected,error,mode,source_n,source_pos;
 unsigned family,alphabet,prev,prev2,left,current,next,previous_op,op,combined;
 const uint8_t*rp,*rend;uint32_t rs,lower,ts;Bits hb,tb;Base base;
}Predict;
static unsigned source_next(Predict*d){if(d->combined)return base_next(&d->base,d->alphabet);if(d->source_pos>=d->source_n)return d->alphabet;return r16(d->source+2*d->source_pos++);}
static void advance(Predict*d){if(d->current==d->alphabet){d->error=3;return;}d->left=d->current;d->current=d->next;d->next=source_next(d);}
static void output_byte(Predict*d,unsigned b){if(d->outsize>=d->outcap){d->error=4;return;}d->out[d->outsize++]=b;}
static void emit(Predict*d,unsigned word){
 unsigned i,prefix,len=0;uint8_t text[64];const uint8_t*p;
 if(word>=d->alphabet){d->error=5;return;}
 if(d->mode==2){output_byte(d,word>>8);output_byte(d,word&255);}
 else if(d->cache&&r16(d->cache+4*((word^(word>>8))&255))==word){p=d->cache+1024+r16(d->cache+4*((word^(word>>8))&255)+2);while(*p)output_byte(d,*p++);}
 else{unsigned blocks=(d->alphabet+15)>>4;p=d->dictionary+4*blocks+r32(d->dictionary+4*(word>>4));for(i=0;i<=(word&15);++i){prefix=*p++;if(prefix>len){d->error=6;return;}len=prefix;while(*p){if(len>=sizeof(text)){d->error=7;return;}text[len++]=*p++;}++p;}for(i=0;i<len;++i)output_byte(d,text[i]);}
 d->prev2=d->prev;d->prev=word;if(++d->words>d->expected)d->error=8;
}
static const uint8_t* find(Predict*d,const uint8_t*ch,unsigned tag,unsigned a,unsigned b,unsigned c){
 uint32_t hi=(tag<<16)|a,lo=(b<<16)|c,first=0,last=r32(ch+8);const uint8_t*rows=d->model+r32(ch+4);
 while(first<last){unsigned mid=(first+last)>>1;const uint8_t*p=rows+24*mid;uint32_t x=r32(p),y=r32(p+4);if(x<hi||(x==hi&&y<lo))first=mid+1;else last=mid;}
 if(first<r32(ch+8)){const uint8_t*p=rows+24*first;if(r32(p)==hi&&r32(p+4)==lo)return p+8;}return 0;
}
static const uint8_t* choose(Predict*d,unsigned channel){
 const uint8_t*ch=d->model+r32(d->model+28)+12*channel,*p=0;
 if(channel==0){if(d->family!=3)p=find(d,ch,4,d->current,d->previous_op,d->prev);if(!p)p=find(d,ch,3,d->current,d->previous_op,0);if(!p&&d->family!=3)p=find(d,ch,5,d->previous_op,0,0);}
 else if(channel<=4)p=find(d,ch,6,d->previous_op,d->op,0);
 else if(d->family==3)p=find(d,ch,7,d->current,d->op,0);
 else{p=find(d,ch,8,d->current,d->prev,d->op);if(!p)p=find(d,ch,9,d->left,d->current,d->op);if(!p)p=find(d,ch,10,d->current,d->next,d->op);if(!p)p=find(d,ch,7,d->current,d->op,0);if(!p)p=find(d,ch,11,d->prev,d->op,0);}
 return p?p:d->model+r32(ch);
}
static unsigned node(Predict*d,const uint8_t*n){
 unsigned count=r16(n),kind=n[2],bits=n[3],i=0;const uint8_t*values=d->model+r32(n+4),*data=d->model+r32(n+8),*aux=d->model+r32(n+12);
 if(count==1)return r16(values);
 if(kind==1){unsigned max=r16(data),len=1;uint32_t v,code;
  if(bits){v=r32(aux+4*peek(&d->hb,bits));if(v&63){take(&d->hb,v&63);return r16(values+2*(v>>6));}len=bits+1;}
  for(;len<=max;++len){const uint8_t*g=data+4+8*len;uint32_t first=r32(g);code=peek(&d->hb,len);if(code>=first&&code-first<r16(g+6)){i=r16(g+4)+code-first;take(&d->hb,len);return r16(values+2*i);}}
  d->error=9;return 0;
 }
 if(kind==5||kind==6){const uint8_t*t;unsigned sym,nb,base;if(kind==6){t=data+4*d->ts;base=r16(t);sym=t[2];nb=t[3];}else{t=data+6*d->ts;sym=r16(t);base=r16(t+2);nb=t[4];}d->ts=base+take(&d->tb,nb);if(sym>=count){d->error=10;return 0;}return r16(values+2*sym);}
 {uint32_t slot,high,start,end;unsigned first=0,last=count;
  if(bits==16){slot=(uint16_t)d->rs;high=d->rs>>16;}else{slot=d->rs&((1u<<bits)-1);high=d->rs>>bits;}
  if(kind==4)i=r16(aux+2*slot);
  else{if(kind==3){unsigned bucketbits=aux[0],bucket=slot>>(bits-bucketbits);first=r16(aux+4+2*bucket);last=r16(aux+4+2*(bucket+1))+1;if(last>count)last=count;}
   while(first<last){unsigned mid=(first+last)>>1;end=r16(data+2*mid);if(!end)end=65536;if(end<=slot)first=mid+1;else last=mid;}i=first;
  }
  if(i>=count){d->error=11;return 0;}start=i?r16(data+2*(i-1)):0;end=r16(data+2*i);if(!end)end=65536;
  d->rs=mul16((uint16_t)(end-start),(uint16_t)high)+slot-start;
  while(d->rs<d->lower){if(d->rp>=d->rend){d->error=12;return 0;}d->rs=(d->rs<<8)|*d->rp++;}return r16(values+2*i);
 }
}
static unsigned symbol(Predict*d,unsigned channel){const uint8_t*n=choose(d,channel);unsigned s=node(d,n);if(s==65535){const uint8_t*ch=d->model+r32(d->model+28)+12*channel;s=node(d,d->model+r32(ch));}return s;}
/* Descriptor: model,payload,size,sourceIDs,sourceN,targetN,actions,dictionary,
   alphabet,baseModel,baseGrammar,basePayload,baseBytes,baseRoots,baseTerminals,map. */
unsigned prediction_decode(const uint8_t*resource,const uint8_t*desc,unsigned mode,uint8_t*out,unsigned capacity,unsigned*error){
 Predict d;unsigned i,actions=r32(desc+24),codec;const uint8_t*payload=resource+r32(desc+4);unsigned size=r32(desc+8);
 d.resource=resource;d.model=resource+r32(desc);d.family=r32(d.model+8);d.alphabet=r32(d.model+12);d.expected=r32(desc+20);d.mode=mode&3;d.combined=d.mode==1;d.cache=(mode&4)?resource+r32(desc+32):0;d.out=out;d.outcap=capacity;d.outsize=d.words=d.error=0;
 d.prev=d.prev2=d.left=d.alphabet+1;d.previous_op=d.op=4;d.dictionary=resource+r32(desc+28);d.source=resource+r32(desc+12);d.source_n=r32(desc+16);d.source_pos=0;d.base.error=0;
 if(d.combined){d.base.model=resource+r32(desc+36);d.base.grammar=resource+r32(desc+40);d.base.mapping=resource+r32(desc+60);d.base.remaining=r32(desc+52);d.base.terminals=r32(desc+56);d.base.pending=0;bits_init(&d.base.bits,resource+r32(desc+44),r32(desc+48));}
 d.current=source_next(&d);d.next=source_next(&d);codec=r32(d.model+16);d.lower=1u<<r32(d.model+32);d.rs=d.lower;d.ts=0;
 bits_init(&d.hb,payload,size);bits_init(&d.tb,payload,0);d.rp=d.rend=payload;
 if(codec==2){if(size<4){*error=13;return 0;}d.rs=bytes32(payload);d.rp=payload+4;d.rend=payload+size;}
 if(codec==4){unsigned nr;if(size<8){*error=23;return 0;}d.rs=bytes32(payload);nr=bytes32(payload+4);if(nr>size-8){*error=24;return 0;}d.rp=payload+8;d.rend=d.rp+nr;bits_init(&d.hb,d.rend,size-8-nr);}
 if(codec==3){unsigned nr;if(size<12){*error=14;return 0;}d.rs=bytes32(payload);d.ts=bytes32(payload+4);nr=bytes32(payload+8);if(nr>size-12){*error=15;return 0;}d.rp=payload+12;d.rend=d.rp+nr;bits_init(&d.tb,d.rend,size-12-nr);}
 for(i=0;i<actions&&!d.error;++i){unsigned op=symbol(&d,0),n,j;d.op=op;if(op>3){d.error=16;break;}n=symbol(&d,1+op);if(!n){d.error=17;break;}
  if(op==0){for(j=0;j<n&&!d.error;++j){emit(&d,d.current);advance(&d);}}
  else if(op==1){for(j=0;j<n&&!d.error;++j)advance(&d);}
  else{for(j=0;j<n&&!d.error;++j){unsigned w;if((d.family==3||d.family==4)&&symbol(&d,5))w=d.current;else w=symbol(&d,6);emit(&d,w);if(op==3)advance(&d);}}
  d.previous_op=op;
 }
 if(d.base.error&&!d.error)d.error=18;
 if(!d.error&&(d.words!=d.expected||d.current!=d.alphabet))d.error=19;
 if(!d.error&&codec>=2&&(d.rs!=d.lower||d.rp!=d.rend))d.error=20;
 if(!d.error&&codec==3&&d.ts!=0)d.error=21;
 if(!d.error&&(d.hb.padding>32||d.tb.padding>32))d.error=22;
 *error=d.error;return d.outsize;
}
#ifdef NATIVE_BENCH
volatile struct{uint32_t mode,input,size,block,window,cap,status,phase,output_n,error,allocated,state_size,decoder_size,out_capacity,stream_size;}control;
uint8_t output[65536];
void benchmark(void){unsigned error=0,n;control.phase=1;n=prediction_decode((const uint8_t*)control.input,(const uint8_t*)control.size,control.mode,output,sizeof(output),&error);control.output_n=n;control.error=error;control.allocated=0;control.state_size=0;control.decoder_size=sizeof(Predict);control.out_capacity=65536;control.stream_size=0;control.phase=2;}
#endif
