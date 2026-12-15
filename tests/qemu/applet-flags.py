#!/usr/bin/env python3
"""Check production metadata adapters with hostile A0 failures and narrow status."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
cross=os.environ.get('CROSS_COMPILE',str(ROOT/'toolchain/build/install/bin/m68k-elf-'))
source = r"""

#include "os3k_applet_internal.h"
#include <stddef.h>
AppletHeader_t system = {.signature = 0xc0ffeead, .id = 0, .name = "System"};
AppletHeader_t first = {
    .signature = 0xc0ffeead, .flags = 0xff000030, .id = 0xafee, .name = "Neo Font - Fixture"};
AppletHeader_t second = {
    .signature = 0xc0ffeead, .flags = 0x10, .id = 0xa123, .name = "Neo Font - Not a font"};
AppletHeader_t third = {.signature = 0xc0ffeead,
                        .flags = 0x20,
                        .id = 0xafef,
                        .name = "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX"};
const AppletHeader_t* table[32] = {&system, &first, &second, &third};
uint32_t calls;
int test(void) {
    if(_OS3K_AppletHeaderById(0xafee) != &first) {
        return 1;
    }
    if(_OS3K_AppletHeaderById(0xffff)) {
        return 2;
    }
    if(_OS3K_AppletHeaderByIndex(1) != &first) {
        return 3;
    }
    if(_OS3K_AppletHeaderByIndex(2) != &second) {
        return 4;
    }
    if(_OS3K_AppletHeaderByIndex(3) != &third) {
        return 5;
    }
    if(_OS3K_AppletHeaderByIndex(31)) {
        return 6;
    }
    if(AppletGetFlags(1) != 0xff000030 || AppletGetFlags(2) != 0x10 || AppletGetFlags(3) != 0x20) {
        return 7;
    }
    if(AppletGetFlags(31) != 0) {
        return 8;
    }
    if(!AppletIsFont(1) || AppletIsFont(2) || !AppletIsFont(3)) {
        return 12;
    }
    if(AppletGetId(1) != 0xafee || AppletGetId(2) != 0xa123 || AppletGetId(3) != 0xafef ||
       AppletGetId(31)) {
        return 13;
    }
    uint32_t before = calls;
    if(AppletGetFlags(0) || AppletGetFlags(32) || AppletGetFlags(0xffffffff) ||
       _OS3K_AppletHeaderById(0)) {
        return 9;
    }
    if(before != calls) {
        return 10;
    }
    const AppletHeader_t* header = (void*)1;
    uint32_t index = 99;
    if(!_OS3K_AppletLookupById(0, &header, &index) || header != &system || index != 0) {
        return 14;
    }
    if(!_OS3K_AppletLookupById(0xafee, &header, &index) || header != &first || index != 1) {
        return 15;
    }
    if(_OS3K_AppletLookupById(0xffff, &header, &index) || header || index) {
        return 16;
    }
    if(!_OS3K_AppletLookupById(0, 0, 0)) {
        return 17;
    }
    table[0] = 0;
    header = (void*)1;
    index = 99;
    if(_OS3K_AppletLookupById(0, &header, &index) || header || index) {
        return 18;
    }
    table[0] = &system;
    system.signature = 0;
    if(_OS3K_AppletLookupById(0, &header, &index)) {
        return 19;
    }
    return 0;
}
"""
mocks = r"""
.text
.globl AppletFindById
AppletFindById:
 move.l calls@GOT.w(%a5),%a0
 addq.l #1,(%a0)
 move.l table@GOT.w(%a5),%a1
 movea.l #1,%a0
 moveq #0,%d0
.Lidloop:
 move.l %d0,%d1
 lsl.l #2,%d1
 tst.l (%a1,%d1.l)
 beq.s .Lidmissing
 movea.l (%a1,%d1.l),%a0
 move.w 20(%a0),%d1
 cmp.w 6(%sp),%d1
 beq.s .Lidreturn
 addq.l #1,%d0
 cmpi.l #32,%d0
 bcs.s .Lidloop
.Lidmissing:
 moveq #0,%d0
.Lidreturn:
 rts
.globl AppletGetName
AppletGetName:
 move.l calls@GOT.w(%a5),%a0
 addq.l #1,(%a0)
 move.l 4(%sp),%d0
 cmpi.l #1,%d0
 bne.s .Lsecond
 move.l first@GOT.w(%a5),%a0
 lea 24(%a0),%a0
 bra.s .Lcopy
.Lsecond:
 cmpi.l #2,%d0
 bne.s .Lthird
 move.l second@GOT.w(%a5),%a0
 lea 24(%a0),%a0
 bra.s .Lcopy
.Lthird:
 cmpi.l #3,%d0
 bne.s .Lbadname
 move.l third@GOT.w(%a5),%a0
 lea 24(%a0),%a0
.Lcopy:
 move.l 8(%sp),%a1
 moveq #35,%d1
.Lloop:
 tst.b (%a0)
 beq.s .Ldone
 move.b (%a0)+,(%a1)+
 dbra %d1,.Lloop
.Ldone:
 clr.b (%a1)
 move.l #0xabcdef01,%d0
 rts
.Lbadname:
 movea.l #1,%a0
 move.l #0xdeadbe00,%d0
 rts
.globl _start
_start:
 lea _GLOBAL_OFFSET_TABLE_(%pc),%a5
 move.l #0x12345678,%d2
 bsr.w test
 cmpi.l #0x12345678,%d2
 beq.s .Lexit
 moveq #11,%d0
.Lexit:
 move.l %d0,%d1
 moveq #1,%d0
 trap #0
.section .note.GNU-stack,"",@progbits
"""
with tempfile.TemporaryDirectory(prefix='applet-flags-') as temp:
    out=Path(temp);(out/'test.c').write_text(source);(out/'mocks.S').write_text(mocks)
    subprocess.run([cross+'gcc','-mno-os3k-relax','-Os','-I'+str(ROOT/'os3k'),
        '-c',str(ROOT/'os3k/os3k_applet.c'),'-o',str(out/'applet.o')],check=True)
    subprocess.run([cross+'as','-m68000',str(out/'mocks.S'),'-o',str(out/'mocks.o')],check=True)
    subprocess.run([cross+'gcc','-m68000', '-mno-os3k-relax','-msoft-float','-msep-data','-fshort-enums',
        '-fomit-frame-pointer','-fno-store-merging','-Os','-ffreestanding','-fno-builtin',
        '-I'+str(ROOT/'os3k'),'-nostdlib','-static','-Wl,--build-id=none',
        str(out/'mocks.o'),str(out/'test.c'),str(out/'applet.o'),
        '-o',str(out/'test')],check=True)
    subprocess.run([os.environ.get('QEMU_M68K','qemu-m68k'),'-cpu','m68000',str(out/'test')],check=True)
print(
    "PASS metadata adapters: ID/index lookup, full names, flags, failure poison, narrow status, range guards, System slot-zero and empty directory"
)
