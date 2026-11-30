#include "Search.h"
/* First indexed match; uses the unchanged production search implementation. */
int search_probe(const uint8_t*bible,unsigned bytes,const uint8_t*index,unsigned ibytes,const char*query,unsigned mode,uint16_t*out){
 BibleSearch_t s;int result=0;unsigned steps=0;
 if(!BibleSearchBegin(&s,bible,bytes,index,ibytes,query,(BibleSearchMode_e)mode))return -3;
 while(result==BIBLE_SEARCH_PENDING&&++steps<100000)result=BibleSearchStep(&s,128);
 out[0]=s.chapter;out[1]=s.matched_word;out[2]=s.previous_match.verse;out[3]=s.matched_end_verse;out[4]=s.matched_end_word;
 return result;
}
