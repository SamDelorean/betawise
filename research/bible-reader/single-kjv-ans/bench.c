#include "Decoder.h"
#include "Search.h"
#include <stddef.h>
/* Freestanding harness support. Decoder.c itself is a snapshotted production
   source or its entropy-only rANS derivative. No model construction/heap. */
void *memset(void*d,int value,size_t n){uint8_t*p=d;while(n--)*p++=(uint8_t)value;return d;}
void *memcpy(void*d,const void*s,size_t n){uint8_t*p=d;const uint8_t*q=s;while(n--)*p++=*q++;return d;}
int memcmp(const void*a,const void*b,size_t n){const uint8_t*p=a,*q=b;while(n--){if(*p!=*q)return *p-*q;++p;++q;}return 0;}
unsigned decode_chapter(const uint8_t*image,uint32_t size,unsigned chapter,uint8_t*out,unsigned cap,unsigned*error){
 BibleDecoder_t decoder;unsigned n=0;int c;
 if(!BibleDecoderInit(&decoder,image,size)||!BibleDecoderOpenChapter(&decoder,chapter)){*error=1;return 0;}
 while((c=BibleDecoderReadByte(&decoder))>=0){if(n>=cap){*error=2;return n;}out[n++]=c;}
 *error=c==-1?0:3;return n;
}
unsigned decoder_size(void){return sizeof(BibleDecoder_t);}
unsigned search_size(void){return sizeof(BibleSearch_t);}
#ifdef NATIVE_BENCH
volatile struct{uint32_t mode,input,size,block,window,cap,status,phase,output_n,error,allocated,state_size,decoder_size,out_capacity,stream_size;}control;
uint8_t output[65536];
void benchmark(void){unsigned error=0,n;control.phase=1;n=decode_chapter((const uint8_t*)control.input,control.size,control.block,output,sizeof(output),&error);control.output_n=n;control.error=error;control.allocated=0;control.state_size=sizeof(BibleSearch_t);control.decoder_size=sizeof(BibleDecoder_t);control.out_capacity=sizeof(output);control.stream_size=0;control.phase=2;}
#endif
