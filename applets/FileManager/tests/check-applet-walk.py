#!/usr/bin/env python3
"""Read-only locator/walker checks; --roms also audits original private images."""

from pathlib import Path
import argparse
import ctypes as C
import hashlib
import json
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
APPLET = HERE.parent


class Layout(C.Structure):
    _fields_ = [
        (x, C.c_uint32)
        for x in (
            "begin",
            "end",
            "ramBase",
            "ramTop",
            "ramBudget",
            "appendRoutine",
            "validatorRoutine",
        )
    ]


class State(C.Structure):
    _fields_ = [
        (x, C.c_uint32)
        for x in ("cursor", "ramRemaining", "liveBytes", "deletedBytes", "count", "mode", "stop")
    ]


class Entry(C.Structure):
    _fields_ = [(x, C.c_uint32) for x in ("address", "size", "ram", "flags")] + [
        ("id", C.c_uint16),
        ("live", C.c_bool),
    ]


STUB = r"""
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include "AppletWalk.h"
uint8_t Memory[0x800000];
unsigned calls;
AppletLayout expected;
uint8_t UsbFilesMemoryByte(uint32_t a) {assert(a<sizeof Memory);return Memory[a];}
static uint32_t Word(uint32_t a) {
 return (uint32_t)Memory[a]<<24 | (uint32_t)Memory[a+1]<<16 |
        (uint32_t)Memory[a+2]<<8 | Memory[a+3];
}
/* Independent reference for the reviewed native validator, used only on host.
 * Feature acceptance executes the located original ROM routine instead. */
bool AppletWalkValidate(uint32_t routine,uint32_t a,uint32_t budget) {
 ++calls;assert(routine==expected.validatorRoutine);
 uint32_t size=Word(a+4),end=a+size,ram=Word(a+8),callback=Word(a+132);
 return Word(a)==0xc0ffeead && size<=expected.end-expected.begin && end<=expected.end &&
        (Word(end-4)==0xcafefeed || Word(end-6)==0xcafefeed) &&
        ram<=expected.ramTop-expected.ramBase && ram<=budget &&
        callback && callback<=expected.end-expected.begin;
}
"""


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--roms", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="file-manager-walk-") as temp:
        out = Path(temp)
        (out / "stub.c").write_text(STUB)
        subprocess.run(
            [
                "cc",
                "-shared",
                "-fPIC",
                "-std=c99",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-DAPPLET_WALK_HOST",
                "-I" + str(HERE / "stubs"),
                "-I" + str(APPLET),
                str(APPLET / "AppletWalk.c"),
                str(out / "stub.c"),
                "-o",
                str(out / "walk.so"),
            ],
            check=True,
        )
        lib = C.CDLL(str(out / "walk.so"))
        memory = (C.c_uint8 * 0x800000).in_dll(lib, "Memory")
        lib.AppletWalkDiscover.argtypes = [C.c_uint32, C.c_uint32, C.c_uint32, C.POINTER(Layout)]
        lib.AppletWalkDiscover.restype = C.c_bool
        lib.AppletWalkBegin.argtypes = [C.POINTER(Layout), C.c_int, C.POINTER(State)]
        lib.AppletWalkNext.argtypes = [C.POINTER(Layout), C.POINTER(State), C.POINTER(Entry)]
        lib.AppletWalkNext.restype = C.c_bool
        lib.AppletWalkTail.argtypes = [C.POINTER(Layout), C.POINTER(C.c_uint32)]
        lib.AppletWalkTail.restype = C.c_bool

        def Put(a, b):
            memory[a : a + len(b)] = b

        def U32(a, n):
            Put(a, n.to_bytes(4, "big"))

        def Clear():
            C.memset(C.addressof(memory), 0xFF, len(memory))

        def Discover(begin, end, system):
            result = Layout()
            assert lib.AppletWalkDiscover(begin, end, system, C.byref(result)), "unique locator"
            C.memmove(
                C.addressof(Layout.in_dll(lib, "expected")), C.addressof(result), C.sizeof(result)
            )
            return result

        # Synthetic code windows exercise operand extraction independently of
        # private firmware availability. --roms verifies every byte shape against
        # hash-qualified originals, not these synthetic placements.
        source = (APPLET / "AppletWalk.c").read_text()

        def Pattern(name):
            body = re.search(r"static const uint8_t " + name + r"\[\] = \{(.*?)\};", source, re.S)[
                1
            ]
            return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-F]{2})", body))

        for newer, codeBegin, codeEnd, base, ceiling, top, start, end in [
            (False, 0x4C0000, 0x500000, 0x4558, 0x3B800, 0x3D800, 0x408000, 0x4C0000),
            (False, 0x5C0000, 0x600000, 0x69C0, 0x7B800, 0x7D800, 0x408000, 0x5C0000),
            (True, 0x410000, 0x470000, 0x1509C, 0x7B800, 0x7D800, 0x470000, 0x800000),
        ]:
            Clear()
            prefix = "New" if newer else "Old"
            a, validator, system = codeBegin + 0x400, codeBegin + 0x65A, codeBegin + 0x900
            Put(a, Pattern(prefix + "Append"))
            Put(validator, Pattern(prefix + "Validator"))
            Put(a + 34, (validator - (a + 34)).to_bytes(2, "big", signed=True))
            U32(a + 16, base)
            U32(a + 24, ceiling)
            U32(validator + (96 if newer else 84), base)
            U32(validator + (104 if newer else 92), top)
            if newer:
                U32(a + 6, 0x1200)
                U32(a + 66, 0x1204)
                U32(validator + 20, 0x1204)
                U32(validator + 28, 0x1200)
                U32(validator + 134, 0x1200)
                U32(0x1200, start)
                U32(0x1204, end)
            else:
                U32(a + 6, start)
                U32(a + 60, end - 0x88)
                U32(validator + 16, end - start)
                U32(validator + 56, end)
                U32(validator + 120, end - start)
            U32(system, 0xC0FFEEAD)
            Put(system + 20, b"\0\0")
            layout = Discover(codeBegin, codeEnd, system)
            assert (layout.begin, layout.end, layout.ramBase, layout.ramTop, layout.ramBudget) == (
                start,
                end,
                base,
                top,
                ceiling - base,
            )
            # An opcode change, inconsistent operands, or duplicate scanner must
            # reject discovery rather than selecting an arbitrary candidate.
            saved = memory[validator + 72]
            memory[validator + 72] ^= 1
            assert not lib.AppletWalkDiscover(codeBegin, codeEnd, system, C.byref(Layout()))
            memory[validator + 72] = saved
            second = a + 0x1000
            Put(second, bytes(memory[a : a + (82 if newer else 74)]))
            Put(second + 34, (validator - (second + 34)).to_bytes(2, "big", signed=True))
            assert not lib.AppletWalkDiscover(codeBegin, codeEnd, system, C.byref(Layout()))
            Put(second, b"\xff" * 82)

            def Image(a, size=150, flags=0xFF000000, ram=16, footer=4, callback=140):
                Put(a, b"\0" * max(size, 136))
                U32(a, 0xC0FFEEAD)
                U32(a + 4, size)
                U32(a + 8, ram)
                U32(a + 16, flags)
                Put(a + 20, b"\x12\x34")
                U32(a + 132, callback)
                U32(a + size - footer, 0xCAFEFEED)

            def Walk(mode=0):
                state = State()
                entry = Entry()
                items = []
                lib.AppletWalkBegin(C.byref(layout), mode, C.byref(state))
                while lib.AppletWalkNext(C.byref(layout), C.byref(state), C.byref(entry)):
                    items.append((entry.address, entry.size, entry.live))
                return state, items

            # 150-byte images force headers off four-byte boundaries; both footer
            # locations, deleted high-byte flags, and low-byte flags are retained.
            Image(start)
            Image(start + 150, flags=0xFE000001, footer=6)
            Image(start + 300, flags=0xFF000001)
            state, items = Walk()
            assert items == [
                (start, 150, True),
                (start + 150, 150, False),
                (start + 300, 150, True),
            ]
            assert (state.cursor, state.liveBytes, state.deletedBytes, state.stop) == (
                start + 450,
                300,
                150,
                1,
            )
            assert state.ramRemaining == ceiling - base
            assert Walk(1)[0].ramRemaining == ceiling - base - 32
            append = C.c_uint32()
            assert (
                lib.AppletWalkTail(C.byref(layout), C.byref(append)) and append.value == start + 450
            )
            Image(start, ram=layout.ramBudget)
            Image(start + 150, ram=1)
            Put(start + 300, b"\xff" * 4)
            assert len(Walk()[1]) == 2 and len(Walk(1)[1]) == 1
            Image(start, footer=6)
            memory[start + 144] ^= 1
            assert not Walk()[1] and Walk()[0].stop == 1
            for size in (0, 151, 0xFFFFFFFF, end - start + 2):
                Image(start)
                U32(start + 4, size)
                calls = C.c_uint.in_dll(lib, "calls").value
                assert not lib.AppletWalkTail(C.byref(layout), C.byref(append))
                assert C.c_uint.in_dll(lib, "calls").value == calls, (
                    "unsafe metadata never enters ROM"
                )
            Image(start, size=end - start)
            assert lib.AppletWalkTail(C.byref(layout), C.byref(append)) and append.value == 0
            for callback in (0, end - start + 1):
                Image(start, callback=callback)
                assert not Walk()[1]
            print(
                "PASS locator/walker:",
                prefix,
                hex(start),
                hex(end),
                "footer variants, word alignment, deletion, RAM modes, full/unsafe tail",
            )
        if args.roms:
            inventory = json.loads((ROOT / "research/abi-audit/rom-inventory.json").read_text())
            for r in inventory:
                Clear()
                data = (ROOT.parent / r["path"]).read_bytes()
                assert hashlib.sha256(data).hexdigest() == r["sha256"]
                extent = 0x60000 if r["name"] == "neo_3_15" else 0x40000
                Put(r["base"], data[:extent])
                if r["name"] == "neo_3_15":
                    U32(0xE8A, 0x470000)
                    U32(0xE8E, 0x800000)
                headers = [
                    m.start() + r["base"]
                    for m in re.finditer(bytes.fromhex("c0ffeead"), data[:extent])
                    if data[m.start() + 20 : m.start() + 22] == b"\0\0"
                    and data[m.start() + 24 : m.start() + 31] == b"System\0"
                ]
                assert len(headers) == 1
                layout = Discover(r["base"], r["base"] + extent, headers[0])
                expected = {
                    "as3000": (0x408000, 0x4C0000, 0x4C2FEE, 0x4C3248),
                    "neo_3_01": (0x408000, 0x5C0000, 0x5C2E3A, 0x5C3094),
                    "neo_3_15": (0x470000, 0x800000, 0x41307A, 0x41330C),
                }[r["name"]]
                assert (
                    layout.begin,
                    layout.end,
                    layout.appendRoutine,
                    layout.validatorRoutine,
                ) == expected
                print("PASS original ROM discovery:", r["name"], *[hex(x) for x in expected])


if __name__ == "__main__":
    Main()
