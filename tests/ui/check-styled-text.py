#!/usr/bin/env python3
"""Styled text: bold, inverse, clipping, proportional fonts and missing-font contracts."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = r'''
#include "os3k.h"
#include <assert.h>
#include <string.h>
static char screen[24][80];
static FontHeader_t font;
static bool available=true;
static unsigned draws;
bool CallSysInt(uint32_t unused, SysInt_e selector, void* out) {
 (void)unused;
 assert(selector==SYS_INT_GET_SYSTEM_FONT_PTR);
 if(available) *(FontHeader_t**)out=&font;
 return available;
}
void DrawBitmap(uint16_t x,uint16_t y,uint16_t w,uint16_t h,const uint8_t* p) {
 assert(w && h && h<=8 && x+w<=80 && y+h<=24);
 ++draws;
 for(unsigned r=0;r<h;++r)for(unsigned c=0;c<w;++c)screen[y+r][x+c]=p[c]>>r&1?'#':'.';
}
static void Clear(void) {memset(screen,' ',sizeof screen);draws=0;}
static void Row(unsigned y,unsigned x,const char* expected) {
 assert(!memcmp(&screen[y][x],expected,strlen(expected)));
 assert(screen[y][x+strlen(expected)]==' ');
}
int main(void) {
 /* Two bands per glyph, 6 by 12: 'A' has one-pixel gaps, 'B' a lone stroke. */
 static uint8_t bitmap[256*12];
 static const uint8_t a[12]={1,0,1,0,1,0, 8,0,0,0,0,0}, b[12]={0,1,1,0,0,0, 0,0,0,0,0,8};
 memcpy(bitmap+'A'*12,a,12);memcpy(bitmap+'B'*12,b,12);
 memcpy(bitmap+0xE9*12,b,12);
 font.height=12;font.max_width=6;font.max_bytes=12;font.bitmap_data=bitmap;
 Clear();
 assert(StyledTextWidth(NULL,"AB",TEXT_STYLE_PLAIN)==12);
 assert(StyledTextWidth(NULL,"AB",TEXT_STYLE_BOLD)==14);
 assert(StyledTextWidth(&font,"AB",TEXT_STYLE_BOLD|TEXT_STYLE_INVERSE)==14);
 assert(DrawStyledText(NULL,3,2,80,"AB",TEXT_STYLE_PLAIN)==15);
 Row(2,3,"#.#.#..##...");Row(13,3,"#..........#");assert(screen[14][3]==' ' && screen[1][3]==' ');
 Clear();
 assert(DrawStyledText(NULL,3,2,80,"AB",TEXT_STYLE_BOLD)==17);
 /* The gaps in 'A' stay open; the last stroke uses the added column. */
 Row(2,3,"#.#.##..###...");Row(13,3,"##..........##"); 
 Clear();
 DrawStyledText(NULL,3,2,80,"AB",TEXT_STYLE_INVERSE);
 Row(2,3,".#.#.##..###");Row(3,3,"############");Row(13,3,".##########.");
 assert(screen[14][3]==' ');
 Clear();
 DrawStyledText(NULL,0,0,80,"A",TEXT_STYLE_BOLD|TEXT_STYLE_INVERSE);
 Row(0,0,".#.#..#");Row(1,0,"#######");
 /* Whole characters only, and the high half of the character set. */
 Clear();
 assert(DrawStyledText(NULL,0,0,12,"AAA",TEXT_STYLE_PLAIN)==12 && draws==4);
 assert(DrawStyledText(NULL,0,0,13,"AAA",TEXT_STYLE_BOLD)==7);
 Clear();assert(DrawStyledText(NULL,0,0,80,"\xE9",0)==6);Row(0,0,".##...");
 /* Proportional fonts use their width and offset tables. */
 static uint8_t widths[256];static uint16_t offsets[256];
 static const uint8_t packed[]={0xFF, 1,2,3,4, 1,2,3,4};
 FontHeader_t proportional={.height=12,.max_width=9,.width_table=widths,
                            .offset_table=offsets,.bitmap_data=packed};
 widths['i']=4;offsets['i']=1;
 Clear();
 assert(StyledTextWidth(&proportional,"ii",TEXT_STYLE_BOLD)==10);
 assert(DrawStyledText(&proportional,0,0,80,"ii",0)==8);Row(0,0,"#.#.#.#.");
 /* Nothing to draw with, nothing to draw, or a glyph beyond the cell buffer. */
 Clear();available=false;
 assert(DrawStyledText(NULL,7,0,80,"A",0)==7 && !StyledTextWidth(NULL,"A",0));
 available=true;assert(DrawStyledText(NULL,7,0,80,NULL,0)==7 && !StyledTextWidth(NULL,NULL,0));
 widths['i']=33;assert(DrawStyledText(&proportional,7,0,80,"i",0)==7);
 font.bitmap_data=0;assert(DrawStyledText(&font,7,0,80,"A",0)==7);
 assert(!draws);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='styled-text-contract-') as tmp:
    tmp = Path(tmp)
    (tmp/'check.c').write_text(SOURCE)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-I'+str(ROOT/'os3k'), str(tmp/'check.c'),
                    str(ROOT/'os3k/os3k_styled_text.c'), '-o', str(tmp/'check')], check=True)
    subprocess.run([str(tmp/'check')], check=True)
print('PASS styled text: bold gaps, inverse cells, two bands, clipping, proportional fonts and missing fonts')
