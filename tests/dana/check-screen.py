#!/usr/bin/env python3
"""Dana screens: rows, hints, keys and list geometry on OS3K Dana and on other models."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = r'''
#include "os3k.h"
#include <assert.h>
#include <string.h>
static char rows[11][133];
static bool dana;
static unsigned row, col, clears;
static int modes[4], mode_count;
static const uint16_t* keys;
static struct {uint8_t first,last,width;int count,exits,set;uint8_t length[8];uint16_t answer;int choice;} list;
bool DanaIsPresent(void) {return dana;}
int32_t DanaScreenSet(DanaScreenMode_e mode) {
 assert(clears && mode_count<4);modes[mode_count++]=mode;
 return dana?0:DANA_E_NOT_DANA;
}
void ClearScreen(void) {memset(rows,0,sizeof rows);++clears;mode_count=0;}
void SetCursor(uint8_t r,uint8_t c,CursorMode_e mode) {
 assert(r>=1 && r<=(dana?10:4) && c>=1 && mode==CURSOR_MODE_HIDE);row=r;col=c;
}
void PutString(const char* s) {
 assert(col-1+strlen(s)<=(dana?93:44));
 for(unsigned i=1;i<col;++i)if(!rows[row][i-1])rows[row][i-1]=' ';
 memcpy(rows[row]+col-1,s,strlen(s));
}
void ScanKeyboard(void) {}
bool IsKeyReady(void) {return true;}
KeyMod_e GetKey(bool special) {assert(!special);return (KeyMod_e)*keys++;}
void DialogInit(bool single,uint8_t first,uint8_t last,uint8_t width) {
 assert(single);list.first=first;list.last=last;list.width=width;list.count=list.exits=0;
}
int DialogAddItem(const char* text,uint8_t length,char marker,int id,Key_e key,size_t size) {
 assert(text && marker==' ' && id==list.count && key==KEY_NONE && size==(size_t)-1);
 list.length[list.count++]=length;return 0;
}
int DialogAddExitKey(Key_e key) {assert(key==KEY_ENTER || key==KEY_ESC);++list.exits;return 0;}
void DialogSetChoice(uint8_t index) {list.set=index;}
void DialogDraw(void) {assert(list.exits==2);}
uint16_t DialogRun(void) {return list.answer;}
int DialogGetChoiceId(void) {return list.choice;}
static void Expect(unsigned r,const char* text) {assert(!strcmp(rows[r],text));}
int main(void) {
 static const uint16_t enter[]={KEY_A,KEY_ENTER|KEY_MOD_KEY_UP,KEY_ENTER};
 static const uint16_t esc[]={KEY_ENTER,KEY_ESC|KEY_MOD_CAPS_LOCK};
 static const uint16_t erase[]={KEY_ENTER,KEY_S|KEY_MOD_LEFTSHIFT};
 static const char longest[]="123456789012345678901234567890123456789012345678901234567890123456";
 const char* items[]={"One",longest};
 dana=true;
 DanaScreenProgress("Title","One.","Two");
 Expect(1,"Title");Expect(2,"");Expect(4,"One. Two");Expect(5,"");Expect(10,"");
 assert(mode_count==2 && modes[0]==DANA_SCREEN_STANDARD && modes[1]==DANA_SCREEN_SHOW);
 DanaScreenProgress("Title","One","Two");Expect(4,"One");Expect(5,"Two");
 DanaScreenProgress("Title","","Two");Expect(4,"");Expect(5,"Two");
 /* Joined up to 90 characters: 66 + '.' + space + 22, and one more. */
 char sentence[70];strcpy(sentence,longest);strcat(sentence,".");
 DanaScreenProgress("Title",sentence,"1234567890123456789012");
 assert(strlen(rows[4])==90);Expect(5,"");
 DanaScreenProgress("Title",sentence,"12345678901234567890123");
 Expect(4,sentence);Expect(5,"12345678901234567890123");
 keys=enter;DanaScreenMessage("Title","One",NULL);
 assert(keys==enter+3);Expect(10,"(Press enter to continue)");assert(mode_count==1);
 keys=enter;assert(DanaScreenConfirm("Title","One",NULL,"copy"));
 Expect(10,"(Press enter to copy)(Press esc to cancel)");
 keys=esc+1;assert(!DanaScreenConfirm("Title","One",NULL,"copy"));
 keys=erase;assert(DanaScreenConfirmErase("Title","One",NULL,"erase") && keys==erase+2);
 Expect(10,"(Press S to erase)(Press esc to cancel)");
 keys=esc;assert(!DanaScreenConfirmErase("Title","One",NULL,"erase") && keys==esc+2);
 list.answer=KEY_ENTER|KEY_MOD_CAPS_LOCK;list.choice=1;
 assert(DanaScreenMenu("Title",items,2,1)==1 && list.set==2);
 assert(list.first==2 && list.last==10 && list.width==62 && list.length[0]==3 && list.length[1]==58);
 Expect(10,"(Press esc key to exit)");
 list.answer=KEY_ESC;assert(DanaScreenMenu("Title",items,2,-1)==-1 && list.set==1);
 assert(DanaScreenMenu("Title",items,2,2)==-1 && list.set==1);
 clears=0;assert(DanaScreenMenu("Title",items,0,0)==-1 && !clears);
 dana=false;
 keys=enter;DanaScreenMessage("Title","One.","Two");
 Expect(1,"Title");Expect(2,"One.");Expect(3,"Two");Expect(4,"(Press enter to continue)");
 keys=erase;assert(DanaScreenConfirmErase("Title","One",NULL,"erase"));Expect(4,"S=erase, esc=cancel");
 keys=enter;assert(DanaScreenConfirm("Title","One",NULL,"copy"));Expect(4,"enter=copy, esc=cancel");
 list.answer=KEY_ENTER;list.choice=0;assert(DanaScreenMenu("Title",items,2,0)==0);
 assert(list.first==2 && list.last==3 && list.width==40 && list.length[1]==36);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='dana-screen-contract-') as tmp:
    tmp = Path(tmp)
    (tmp/'check.c').write_text(SOURCE)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    '-I'+str(ROOT/'os3k'), str(tmp/'check.c'),
                    str(ROOT/'os3k/os3k_dana_screen.c'), '-o', str(tmp/'check')], check=True)
    subprocess.run([str(tmp/'check')], check=True)
print('PASS Dana screens: layout rows, joined lines, hints, keys, lists and the four-row fallback')
