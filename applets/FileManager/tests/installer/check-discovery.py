#!/usr/bin/env python3
"""Read-only structural discovery against hash-qualified private firmware."""

from pathlib import Path
import argparse
import ctypes as C
import hashlib
import json
import struct
import subprocess
import tempfile
import runpy
import re

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
WS = ROOT.parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--roms", action="store_true")
args = parser.parse_args()
catalog = runpy.run_path(str(HERE / "check-catalog.py"))
Device = catalog["Device"]
Identity = catalog["Identity"]


class Layout(C.Structure):
    _fields_ = [
        (x, C.c_uint32)
        for x in [
            "begin",
            "end",
            "ramBase",
            "ramTop",
            "ramBudget",
            "appendRoutine",
            "validatorRoutine",
        ]
    ]


class Workspace(C.Structure):
    _fields_ = [(x, C.c_uint32) for x in ["bank0", "bank1", "scratch", "end", "unit"]]


class Firmware(C.Structure):
    _fields_ = [("applets", Layout)] + [
        (x, C.c_uint32)
        for x in [
            "system",
            "codeBegin",
            "codeEnd",
            "directory",
            "smallEnd",
            "hookOperand",
            "original",
            "trampoline",
            "bootstrap",
            "ramEnd",
            "ramInit",
            "ramFullInit",
            "ramProgress",
            "ramStartup",
            "ramIds",
        ]
    ]


with tempfile.TemporaryDirectory(prefix="fm-discovery-") as temporary:
    out = Path(temporary)
    (out / "Stub.c").write_text("""#include <stdint.h>
#include <stdbool.h>
#include "FlashEngine.h"
uint8_t Memory[0x800000];
uint8_t UsbFilesMemoryByte(uint32_t a) {return Memory[a];}
int32_t FlashEngineHostRun(FlashCommand* c) {(void)c;return -3;}
bool AppletWalkValidate(uint32_t a,uint32_t b,uint32_t c) {(void)a;(void)b;(void)c;return false;}
""")
    so = out / "discover.so"
    subprocess.run(
        [
            "cc",
            "-shared",
            "-fPIC",
            "-std=c99",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-DFLASH_ENGINE_HOST",
            "-DAPPLET_WALK_HOST",
            "-DBOOTSTRAP_INSTALL_HOST",
            "-I" + str(APP / "tests/stubs"),
            "-I" + str(APP),
            *[
                str(APP / x)
                for x in [
                    "FlashEngine.c",
                    "FlashCatalog.c",
                    "AppletWalk.c",
                    "FirmwareDiscovery.c",
                    "BootstrapInstall.c",
                ]
            ],
            str(out / "Stub.c"),
            "-o",
            str(so),
        ],
        check=True,
    )
    code = C.CDLL(str(so))
    memory = (C.c_uint8 * 0x800000).in_dll(code, "Memory")
    code.FlashCatalogLegacy.argtypes = [
        C.c_uint16,
        C.c_uint16,
        C.c_uint8,
        C.c_uint8,
        C.c_uint32,
        C.POINTER(Identity),
    ]
    code.BootstrapWorkspaceFind.argtypes = [
        C.POINTER(Device),
        C.POINTER(Firmware),
        C.c_uint32,
        C.POINTER(Workspace),
    ]
    code.BootstrapWorkspaceFind.restype = C.c_bool
    code.FirmwareDiscover.argtypes = [C.POINTER(Device), C.c_uint32, C.POINTER(Firmware)]
    code.FirmwareDiscover.restype = C.c_bool

    def U32(a, value):
        memory[a : a + 4] = value.to_bytes(4, "big")

    def Put(a, value):
        memory[a : a + len(value)] = value

    inventory = json.loads((ROOT / "research/abi-audit/rom-inventory.json").read_text())
    smalls = (
        {
            r["name"]: r
            for r in json.loads(
                (ROOT / "research/flash-b3/shared-library-init/updater-stream.json").read_text()
            )["smallroms"]
        }
        if args.roms
        else {}
    )
    for r in inventory:
        C.memset(C.addressof(memory), 255, len(memory))
        neo = r["name"] != "as3000"
        new = r["name"] == "neo_3_15"
        directory = 0xE0A if new else 0xDDA if neo else 0xD82
        if args.roms:
            data = (WS / r["path"]).read_bytes()
            assert hashlib.sha256(data).hexdigest() == r["sha256"]
            small = (WS / smalls[r["name"]]["path"]).read_bytes()
            assert hashlib.sha256(small).hexdigest() == smalls[r["name"]]["sha256"]
            Put(0x400000, small)
            cursor = 0
            for p in range(0x50, 0x70, 8):
                address, length = struct.unpack_from(">II", data, p)
                if not address and not length:
                    break
                Put(address, data[cursor : cursor + length])
                cursor += length
            system = r["base"] + int.from_bytes(data[0x48:0x4C], "big")
        else:
            # Deliberately shifted code/data locations: the locator must derive
            # relationships, not recognize addresses of the private fixtures.
            base = r["base"]
            extent = 0x60000 if new else 0x40000
            system = base + 0x10000
            start = 0x470000 if new else 0x408000
            end = 0x800000 if new else base
            ramEnd = 0x80000 if neo else 0x40000
            ramTop = ramEnd - 0x2800
            ramBase = 0x1509C if new else 0x69C0 if neo else 0x4558
            Put(base, b"\xff\xff\xff\xff\x00\x01")
            U32(base + 0x48, system - base)
            U32(base + 0x50, base)
            U32(base + 0x54, extent)
            U32(base + 0x58, 0x406000 if neo else 0x404000)
            U32(base + 0x5C, 16)
            U32(system, 0xC0FFEEAD)
            U32(system + 4, extent)
            U32(system + 8, ramBase - 4)
            Put(system + 20, b"\0\0")
            text = (APP / "AppletWalk.c").read_text()
            prefix = "New" if new else "Old"

            def Pattern(name):
                body = re.search(
                    r"static const uint8_t " + name + r"\[\] = \{(.*?)\};", text, re.S
                )[1]
                return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-F]{2})", body))

            append, validator = base + 0x400, base + 0x65A
            Put(append, Pattern(prefix + "Append"))
            Put(validator, Pattern(prefix + "Validator"))
            Put(append + 34, (validator - append - 34).to_bytes(2, "big", signed=True))
            U32(append + 16, ramBase)
            U32(append + 24, ramTop - 0x2000)
            U32(validator + (96 if new else 84), ramBase)
            U32(validator + (104 if new else 92), ramTop)
            if new:
                U32(append + 6, 0xE8A)
                U32(append + 66, 0xE8E)
                U32(validator + 20, 0xE8E)
                U32(validator + 28, 0xE8A)
                U32(validator + 134, 0xE8A)
            else:
                U32(append + 6, start)
                U32(append + 60, end - 0x88)
                U32(validator + 16, end - start)
                U32(validator + 56, end)
                U32(validator + 120, end - start)
            init = 0x3568
            startup = 0x3556
            Put(
                base + 0x1000,
                bytes.fromhex("2e3c")
                + struct.pack(">I", ramTop)
                + bytes.fromhex("0c790d89")
                + struct.pack(">I", init - 2),
            )
            Put(
                base + 0x1020,
                bytes.fromhex("287c")
                + struct.pack(">I", directory)
                + bytes.fromhex("247c")
                + struct.pack(">I", directory + 128)
                + bytes.fromhex("2c7c000034ce0c792675")
                + struct.pack(">I", init)
                + bytes.fromhex("6700018c"),
            )
            Put(base + 0x1040, bytes.fromhex("2039") + struct.pack(">I", startup - 8))
            Put(
                base + 0x1300,
                bytes.fromhex("207c")
                + struct.pack(">I", directory + 128 + 64)
                + bytes.fromhex("21ac00107800207c")
                + struct.pack(">I", directory + 128 + 192)
                + bytes.fromhex("21ac00807800"),
            )
            Put(
                base + 0x1100,
                bytes.fromhex("33fc2675") + struct.pack(">I", init) + bytes.fromhex("423900003d6a"),
            )
            Put(
                base + 0x1200,
                bytes.fromhex("48e703087cff287c")
                + struct.pack(">I", directory)
                + bytes.fromhex("0c79ffff")
                + struct.pack(">I", startup)
                + bytes.fromhex("30280014b079")
                + struct.pack(">I", startup),
            )
            trampoline = base + extent - 0x68
            warm = base + 0x80
            Put(trampoline, bytes.fromhex("027cf0ff4ef9") + struct.pack(">I", warm))
            Put(
                warm,
                bytes.fromhex("2e7c")
                + struct.pack(">I", ramEnd - 16)
                + bytes.fromhex("2c7c000000004ef9")
                + struct.pack(">I", base + 0x2000),
            )
            Put(
                0x400200,
                bytes.fromhex("4eb9") + struct.pack(">I", trampoline) + bytes.fromhex("4e75"),
            )
        U32(directory, system)
        if new:
            U32(0xE8A, 0x470000)
            U32(0xE8E, 0x800000)
        identity = Identity()
        assert (
            code.FlashCatalogLegacy(
                0x20 if neo else 0x89,
                0x2257 if neo else 0x99,
                2 if neo else 1,
                0,
                0x80000 if neo else 0x40000,
                C.byref(identity),
            )
            == 0
        )
        if neo and not new:
            # Older Neo's native layout addresses a 2 MiB AMD bottom-boot part.
            assert code.FlashCatalogLegacy(1, 0x2249, 2, 0, 0x80000, C.byref(identity)) == 0
        result = Firmware()
        ok = code.FirmwareDiscover(C.byref(identity.device), directory, C.byref(result))
        assert ok, r["name"]
        expected = (
            (0x406000, 0x405F98, 0x35F8, 0x35E6)
            if new
            else (0x406000, 0x405F98, 0x35F8, 0x35E6)
            if neo
            else (0x404000, 0x403F98, 0x3568, 0x3556)
        )
        print(
            r["name"],
            *[
                hex(getattr(result, k))
                for k in [
                    "smallEnd",
                    "hookOperand",
                    "original",
                    "trampoline",
                    "bootstrap",
                    "ramInit",
                    "ramProgress",
                    "ramStartup",
                    "ramIds",
                ]
            ],
            flush=True,
        )
        assert result.ramIds in (directory + 128, directory + 136)
        assert result.smallEnd == expected[0] and result.trampoline == expected[1]
        assert (result.original & result.trampoline) == result.trampoline
        for address in [
            result.hookOperand - 2,
            result.codeBegin + 0x50,
            result.applets.appendRoutine,
        ]:
            saved = memory[address]
            memory[address] ^= 1
            assert not code.FirmwareDiscover(
                C.byref(identity.device), directory, C.byref(Firmware())
            ), hex(address)
            memory[address] = saved
        workspace = Workspace()
        assert code.BootstrapWorkspaceFind(
            C.byref(identity.device), C.byref(result), result.applets.begin, C.byref(workspace)
        )
        assert workspace.unit == (0x10000 if neo else 0x20000)
        # Full scratch capacity is required even on a top-boot part whose last
        # eight sectors are only 8 KiB. The smaller tail remains reserved.
        if new:
            top = Identity()
            assert code.FlashCatalogLegacy(0x20, 0x2256, 2, 0, 0x80000, C.byref(top)) == 0
            assert code.BootstrapWorkspaceFind(
                C.byref(top.device), C.byref(result), result.applets.begin, C.byref(workspace)
            )
            assert (workspace.bank0, workspace.scratch, workspace.end, workspace.unit) == (
                0x7C0000,
                0x7E0000,
                0x800000,
                0x10000,
            )
        assert code.BootstrapWorkspaceFind(
            C.byref(identity.device), C.byref(result), result.applets.begin, C.byref(workspace)
        )
        occupied = workspace.bank0
        memory[occupied] = 0
        replacement = Workspace()
        found = code.BootstrapWorkspaceFind(
            C.byref(identity.device), C.byref(result), result.applets.begin, C.byref(replacement)
        )
        if neo:
            assert found and replacement.scratch + replacement.unit <= occupied
            assert memory[occupied] == 0
        else:
            assert not found
        memory[occupied] = 255
        if new:
            # A 2 MiB Neo may retain disconnected legacy bytes in its last
            # sector. Reserve three earlier blank main sectors without erasing
            # that fringe or counting it as archive/app installation space.
            two = Identity()
            assert code.FlashCatalogLegacy(1, 0x2249, 2, 0, 0x80000, C.byref(two)) == 0
            short = Firmware()
            C.memmove(C.byref(short), C.byref(result), C.sizeof(short))
            short.applets.end = 0x600000
            memory[0x5FFC00] = 0x12
            assert code.BootstrapWorkspaceFind(
                C.byref(two.device), C.byref(short), short.applets.begin, C.byref(workspace)
            )
            assert (workspace.bank0, workspace.bank1, workspace.scratch, workspace.end) == (
                0x5C0000,
                0x5D0000,
                0x5E0000,
                0x600000,
            )
            assert memory[0x5FFC00] == 0x12
            memory[0x5FFC00] = 255
        # Stray non-FF tail cannot be silently accepted as space to program.
        memory[result.bootstrap] = 0
        assert not code.FirmwareDiscover(C.byref(identity.device), directory, C.byref(Firmware()))
        print(
            "PASS "
            + ("private" if args.roms else "synthetic")
            + " discovery and altered-code/tail refusal:",
            r["name"],
            flush=True,
        )
