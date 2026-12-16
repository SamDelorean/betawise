#!/usr/bin/env python3
"""Read-only capacity calculations against bounded, synthetic native metadata."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r"""
#include "os3k.h"
#include "Space.h"
#include "UsbLayout.h"
#include <assert.h>
static UsbLayout native;
const UsbLayout* UsbFilesLayout(void) {return &native;}
static unsigned model, closes, queries, appends;
static uint32_t freeRam, append, heap, begin, end;
uint8_t UsbStorageModel(void) {return model;}
void FileClose(void) {++closes;}
uint32_t FileGetFreeSpace(void) {++queries;return freeRam;}
bool AppletWalkTail(const AppletLayout* l, uint32_t* a) {
 ++appends;if(append && (append<l->begin || append>l->end))return false;
 *a=append;return true;
}
uint8_t UsbFilesMemoryByte(uint32_t a) {
 if(a>=0x354e && a<0x3552)return heap>>(8*(0x3551-a));
 if(a>=0x35de && a<0x35e2)return heap>>(8*(0x35e1-a));
 if(a>=0x35a6 && a<0x35aa)return heap>>(8*(0x35a9-a));
 if(a>=0xe8a && a<0xe8e)return begin>>(8*(0xe8d-a));
 if(a>=0xe8e && a<0xe92)return end>>(8*(0xe91-a));
 return 0;
}
int main(void) {
 SpaceInfo s;
 for(unsigned fixture=1;fixture<=3;++fixture) {
  model=fixture==1?1:2;
  uint32_t top=model==2?0x7d800:0x3d800, base=model==2?0x1509c:0x4558;
  begin=model==2?0x470000:0x408000;end=model==2?0x800000:0x4c0000;
  native.folders=model==1?0xf42:0xfd2;
  if(fixture==3){native.folders=0xf9a;base=0x69c0;begin=0x408000;end=0x5c0000;}
  native.applets=(AppletLayout){begin,end,base,top,0,0,0};
  heap=top-8192;freeRam=top-base-16384;append=begin+512;
  SpaceRead(&s);
  assert(s.ramKnown && s.romKnown);
  assert(s.ramTotal==top-base && s.ramFree==freeRam);
  assert(s.romTotal==end-begin && s.romFree==end-append);
  append=0;SpaceRead(&s);assert(s.romKnown && s.romFree==0);
  append=end+2;SpaceRead(&s);assert(!s.romKnown);
  append=begin-2;SpaceRead(&s);assert(!s.romKnown);
  heap=base-1;SpaceRead(&s);assert(!s.ramKnown);
  heap=top;freeRam=top-base+1;SpaceRead(&s);assert(!s.ramKnown);
 }
 unsigned c=closes,q=queries,a=appends;
 model=0;SpaceRead(&s);assert(!s.ramKnown && !s.romKnown);
 assert(closes==c && queries==q && appends==a);
 return 0;
}
"""
with tempfile.TemporaryDirectory(prefix="file-manager-space-") as temp:
    out = Path(temp)
    source = out / "fixture.c"
    source.write_text(SOURCE)
    binary = out / "check"
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-misleading-indentation",
            "-I" + str(ROOT / "tests/stubs"),
            "-I" + str(ROOT),
            str(ROOT / "Space.c"),
            str(source),
            "-o",
            str(binary),
        ],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
print("PASS capacity bounds, unknown ROM, global RAM query, full tail")
