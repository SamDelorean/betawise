#!/usr/bin/env python3
"""Exercise real message handling with a temporarily exhausted timer pool."""
from pathlib import Path
import subprocess
import tempfile

APP = Path(__file__).resolve().parents[1]
source = (APP / 'BrainWise.c').read_text()
first = source.index('APPLET_HEADER_BEGIN')
last = source.index('APPLET_HEADER_END') + len('APPLET_HEADER_END')
source = source[:first] + source[last:]
fixture = r'''
#include <assert.h>
static uint8_t storage[896];
static unsigned starts, failures, cursor_column;
static bool slot_active;
static TimerId_t active_handle;
static uint32_t clock_ms;
void* BorrowForegroundStorage(size_t* capacity) { *capacity=sizeof storage;return storage; }
uint32_t GetUptimeMilliseconds(void) { return clock_ms; }
int32_t TimerStart(uint16_t delay, volatile uint8_t* flag, TimerCallback_t callback, TimerId_t* id) {
    (void)flag;(void)callback;++starts;assert(delay && delay<=10000);
    if(failures) { --failures;*id=TIMER_ID_INVALID;return TIMER_ERROR_UNAVAILABLE; }
    assert(!slot_active);slot_active=true;active_handle=starts;
    *id=active_handle;return TIMER_OK;
}
void TimerCancel(TimerId_t id) { if(slot_active && id==active_handle)slot_active=false; }
void ClearScreen(void) {}
void SetCursorMode(CursorMode_e mode) { assert(mode==CURSOR_MODE_HIDE); }
void SetCursor(uint8_t row,uint8_t column,CursorMode_e mode) {
    assert(row>=1 && row<=4 && column>=1 && column<=40);
    assert(mode==CURSOR_MODE_HIDE);cursor_column=column;
}
void PutChar(char value) { (void)value;assert(cursor_column<=40);++cursor_column; }
void ClearRowCols(uint8_t row,uint8_t first,uint8_t last) { (void)row;(void)first;(void)last; }
void DrawTextSpan(TextSpanMode_e mode,const TextPosition_t* first,const TextPosition_t* last,const TextPosition_t* cursor) {
    (void)mode;(void)first;(void)last;(void)cursor;
}
void DrawBitmap(uint16_t x,uint16_t y,uint16_t width,uint16_t height,const uint8_t* bits) {
    (void)x;(void)y;(void)width;(void)height;(void)bits;
}
void RasterOp(uint16_t x,uint16_t y,uint16_t width,uint16_t height,uint8_t* bits,RopCode_e operation) {
    (void)x;(void)y;(void)width;(void)height;(void)bits;(void)operation;
}
int main(void) {
    uint32_t status;
    ProcessMessage(MSG_INIT,0,&status);
    ProcessMessage(MSG_SETFOCUS,0,&status);
    failures=2;
    ProcessMessage(MSG_CHAR,'\r',&status);
    assert(brain.mode==BW_PLAY && !timer_armed && !timer_event && starts==1);
    ProcessMessage(MSG_IDLE,0,&status);
    assert(!timer_armed && starts==2);
    ProcessMessage(MSG_IDLE,0,&status);
    assert(timer_armed && starts==3);
    unsigned lane=0;
    while(brain.enemies[lane].active!=1)++lane;
    unsigned position=brain.enemies[lane].x;
    clock_ms=200;slot_active=false;timer_event=TIMER_EVENT_EXPIRED;
    ProcessMessage(MSG_IDLE,0,&status);
    assert(brain.enemies[lane].x<position && timer_armed);
    char answer[5];strcpy(answer,brain.enemies[lane].answer);
    for(const char* digit=answer;*digit;++digit)ProcessMessage(MSG_CHAR,*digit,&status);
    assert(brain.hits==1 && !brain.input_length && timer_armed);
    for(unsigned event=0;event<500;++event) {
        clock_ms+=10;
        if(event%2) {
            slot_active=false;timer_event=TIMER_EVENT_EXPIRED;
            ProcessMessage(MSG_IDLE,0,&status);
        } else ProcessMessage(MSG_CHAR,'z',&status);
        assert(brain.mode==BW_PLAY && timer_armed && slot_active);
    }
    ProcessMessage(MSG_KILLFOCUS,0,&status);
    assert(!timer_armed && !slot_active);
    puts("PASS message timers: 500 cancel/expire/rearm cycles with one slot, allocation failure/retry, idle movement and digit-only auto-fire without Enter");
}
'''
with tempfile.TemporaryDirectory(prefix='brainwise-timers-') as temporary:
    directory = Path(temporary)
    unit = directory / 'messages.c'
    unit.write_text(source + fixture)
    executable = directory / 'messages'
    sources = ['MathDefense.c', 'MathExpression.c', 'Pixels.c', 'MathDefenseDisplay.c',
               'PracticeMenu.c', 'NumberHunt.c', 'WordGames.c', 'AS3000Layout.c',
               'AS3000Display.c', 'tests/WordSourceStub.c']
    subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-O2',
                    '-DBW_AS3000=1', '-DBW_CACHE_BITMAPS=0', '-I' + str(APP),
                    '-I' + str(APP.parents[1] / 'os3k'), str(unit),
                    *[str(APP / name) for name in sources], '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
