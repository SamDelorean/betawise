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
parser.add_argument("--all-roms", action="store_true", help="Include private intermediate Neo packages")
args = parser.parse_args()
args.roms |= args.all_roms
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
    _fields_ = [(x, C.c_uint32) for x in ["scratch", "end", "unit", "first"]]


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
            "-DOS3K_ROM_HOST",
            "-I" + str(ROOT / "os3k"),
            str(ROOT / "os3k/os3k_rom.c"),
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
                    "UsbLayout.c",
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
    code.BootstrapWorkspaceLocate.argtypes = [
        C.POINTER(Device), C.POINTER(Firmware), C.c_uint32, C.c_uint32, C.POINTER(Workspace)
    ]
    code.BootstrapWorkspaceLocate.restype = C.c_bool
    code.FirmwareDiscover.argtypes = [C.POINTER(Device), C.c_uint32, C.POINTER(Firmware)]
    code.FirmwareDiscover.restype = C.c_bool

    def U32(a, value):
        memory[a : a + 4] = value.to_bytes(4, "big")

    def Put(a, value):
        memory[a : a + len(value)] = value

    # Exercise the shared SDK resolver without firmware. A dispatcher mask
    # can index beyond the end of an actual table, so check both limits.
    dispatch = code._OS3K_RomDispatch
    target = code._OS3K_RomTarget
    table_type = C.c_uint32 * 4
    dispatch.argtypes = [C.c_uint32, C.c_uint32, C.POINTER(table_type)]
    dispatch.restype = C.c_bool
    target.argtypes = [C.POINTER(table_type), C.c_uint32, C.c_uint32]
    target.restype = C.c_uint32
    resolved = table_type()
    begin, end, table = 0x410000, 0x411000, 0x410800
    U32(0x28, begin)
    Put(begin, bytes.fromhex("206f000230100280000003fc41f900410800d1c05c8f20504ed0"))
    for mask in (0x3fc, 0x7fc):
        U32(begin + 8, mask)
        assert dispatch(begin, end, resolved)
        U32(table + mask, end - 8)
        assert target(resolved, mask // 4, 8) == end - 8
        assert not target(resolved, mask // 4, 9)
        assert not target(resolved, mask // 4 + 1, 2)
        assert not target(resolved, 0xffffffff, 2)
        assert not target(resolved, 0, 2)
        U32(table, begin + 1)
        assert not target(resolved, 0, 2)
        U32(table, 0)
    U32(begin + 14, end - 4)
    assert dispatch(begin, end, resolved) and not target(resolved, 1, 2)
    U32(begin + 8, 0xffc)
    assert not dispatch(begin, end, resolved) and not any(resolved)
    print("PASS private SDK A-line dispatcher and target bounds")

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
    if args.all_roms:
        for r in json.loads((ROOT / "research/syscalls/display/rasterop-discovery/intermediate-roms.json").read_text()):
            inventory.append(r)
            smalls[r["name"]] = {"path": r["small_path"], "sha256": r["small_sha256"]}
    # Independent operand expectations for each fixture. None link into the applet.
    profiles = {
        "as3000": (0xd82, 0xf42, 0x4226, 0),
        "neo_3_01": (0xdda, 0xf9a, 0x4360, 0),
        "neo_3_2": (0xdda, 0xf9a, 0x4360, 0),
        "neo_3_4": (0xde6, 0xfae, 0x4374, 0xe66),
        "neo_3_7": (0xde6, 0xfae, 0x4374, 0xe66),
        "neo_3_8_sc": (0xe08, 0xfd0, 0x43ea, 0xe88),
        "neo_3_15": (0xe0a, 0xfd2, 0x48b6, 0xe8a),
    }
    for r in inventory:
        C.memset(C.addressof(memory), 255, len(memory))
        neo = r["name"] != "as3000"
        directory, folders, slot, globals_base = profiles[r["name"]]
        new = bool(globals_base)
        isp = r["name"] == "neo_3_15"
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
                cursor += (length + 1023) & ~1023 if neo else length
            handler = data.index(bytes.fromhex("206f0002301002800000"))
            U32(0x28, r["base"] + handler)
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
            start = r["base"] + int.from_bytes(data[0x54:0x58], "big") if args.roms else 0x470000
            if args.roms:
                assert struct.pack(">HII", 0x23fc, start, globals_base) in data
            U32(globals_base, start)
            U32(globals_base + 4, 0x800000)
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
        external_hook = r["name"] == "neo_3_8_sc"
        assert ok == (not external_hook), r["name"]
        if args.roms:
            class UsbLayout(C.Structure):
                _fields_ = [("applets", Layout)] + [
                    (x, C.c_uint32) for x in ("directory", "folders", "begin", "end", "callback", "slot", "board", "clipboard")
                ] + [("controller", C.c_bool)]

            def discover():
                usb = UsbLayout()
                code.UsbLayoutDiscover.restype = C.c_bool
                valid = code.UsbLayoutDiscover(2 if neo else 1, directory, C.byref(usb))
                return usb if valid else None

            usb = discover()
            assert usb and usb.folders == folders and usb.slot == slot, r["name"]
            assert usb.clipboard == folders + 0x2508
            assert usb.applets.begin == (start if new else 0x408000)
            assert usb.applets.end == (0x800000 if new else r["base"])
            assert usb.controller == (isp or not neo), r["name"]
            assert usb.board == (0x41a if isp else 0)
            # Unrelated package changes pass. Broken folder operands must fail.
            memory[usb.begin + 0x30] ^= 1
            assert discover().controller == usb.controller
            memory[usb.begin + 0x30] ^= 1
            U32(0x28, usb.end - 2)
            assert discover() is None
            U32(0x28, usb.begin + handler)
            table = int.from_bytes(data[handler+14:handler+18], "big")
            operand = int.from_bytes(memory[table+126*4:table+127*4], "big") + 17
            memory[operand] ^= 2
            assert discover() is None
            memory[operand] ^= 2
            if isp:
                # A plausible but inconsistent IRQ slot must disable takeover.
                wrapper = usb.begin + data.index(bytes.fromhex("48e7c1c02e38f30c08070014"))
                for offset in (16, 24):
                    U32(wrapper + offset, slot + 4)
                assert not discover().controller
                for offset in (16, 24):
                    U32(wrapper + offset, slot)
                memory[usb.callback + 1] ^= 2
                assert not discover().controller
                memory[usb.callback + 1] ^= 2
                # Relocate the stock callback without changing its ABI.
                pointer = usb.begin + data.index(bytes.fromhex("48790041ff82")) + 2
                moved = usb.end - 0x200
                original = bytes(memory[moved:moved + 26])
                Put(moved, bytes(memory[usb.callback:usb.callback + 26]))
                U32(pointer, moved)
                relocated = discover()
                assert relocated.controller and relocated.callback == moved
                U32(pointer, usb.callback)
                Put(moved, original)
            print("PASS native table and USB layout", r["name"])
            if external_hook:
                # This package boots through its third segment, inside the
                # applet interval. The current workspace cannot own that code.
                target = 0x5fff98
                assert struct.pack(">HIH", 0x4eb9, target, 0x4e75) in small
                assert usb.applets.begin <= target < usb.applets.end
                assert bytes(memory[target:target+10]) == bytes(memory[usb.end-104:usb.end-94])
                print("PASS refusal of external warm-start hook", r["name"])
                continue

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
            assert (workspace.scratch, workspace.end, workspace.unit) == (
                0x7E0000,
                0x7F0000,
                0x10000,
            )
        assert code.BootstrapWorkspaceFind(
            C.byref(identity.device), C.byref(result), result.applets.begin, C.byref(workspace)
        )
        occupied = workspace.scratch
        memory[occupied] = 0
        replacement = Workspace()
        found = code.BootstrapWorkspaceFind(
            C.byref(identity.device), C.byref(result), result.applets.begin, C.byref(replacement)
        )
        assert found and replacement.scratch + replacement.unit <= occupied
        # Installed bounds must never slide past dirty scratch or a new applet.
        for append, end, valid in [
            (occupied, workspace.end, True),
            (occupied + 2, workspace.end, False),
            (result.applets.begin, workspace.end - 2, False),
            (result.applets.begin, result.applets.end + 2, False),
        ]:
            assert code.BootstrapWorkspaceLocate(
                C.byref(identity.device), C.byref(result), append, end, C.byref(replacement)
            ) == valid
            if valid:
                assert replacement.scratch == occupied
        assert memory[occupied] == 0
        memory[occupied] = 255
        if new:
            # A 2 MiB Neo may retain disconnected legacy bytes in its last
            # sector. Reserve one earlier blank main sector without erasing
            # that fringe or counting it as archive/app installation space.
            two = Identity()
            assert code.FlashCatalogLegacy(1, 0x2249, 2, 0, 0x80000, C.byref(two)) == 0
            short = Firmware()
            C.memmove(C.byref(short), C.byref(result), C.sizeof(short))
            short.applets.end = 0x600000
            saved_byte = memory[0x5FFC00]
            memory[0x5FFC00] = 0x12
            assert code.BootstrapWorkspaceFind(
                C.byref(two.device), C.byref(short), short.applets.begin, C.byref(workspace)
            )
            assert (workspace.scratch, workspace.end) == (
                0x5E0000,
                0x5F0000,
            )
            assert memory[0x5FFC00] == 0x12
            memory[0x5FFC00] = saved_byte
        if args.roms and isp:
            # System 3.15 reads the SmallROM byte at 400414 on a 2 MiB
            # device. Pair each real SmallROM with the limit it selects.
            original_small = bytes(memory[0x400000:0x406000])
            legacy = smalls["neo_3_01"]
            old = (WS / legacy["path"]).read_bytes()
            assert hashlib.sha256(old).hexdigest() == legacy["sha256"]
            assert old[0x414] == 0 and small[0x414] == 1
            assert not code.FirmwareDiscover(C.byref(two.device), directory, C.byref(Firmware()))
            for rom, limit, operand, target in [
                (small, 0x600000, 0x401440, 0x46FF98),
                (old, 0x5F0000, 0x40132A, 0x5FFF98),
            ]:
                Put(0x400000, rom.ljust(0x6000, b"\xff"))
                U32(globals_base + 4, limit)
                found = Firmware()
                assert code.FirmwareDiscover(C.byref(two.device), directory, C.byref(found))
                assert (found.applets.end, found.hookOperand, found.original) == (limit, operand, target)
                assert code.BootstrapWorkspaceFind(
                    C.byref(two.device), C.byref(found), found.applets.begin, C.byref(workspace)
                )
                assert (workspace.scratch, workspace.end) == (0x5E0000, 0x5F0000)
                # A mismatched RAM limit either exposes the legacy code to
                # applet writes or admits two plausible hooks. Fail closed.
                U32(globals_base + 4, 0x600000 if limit == 0x5F0000 else 0x5F0000)
                assert not code.FirmwareDiscover(C.byref(two.device), directory, C.byref(Firmware()))
            Put(0x400000, original_small)
            U32(globals_base + 4, 0x800000)
            print("PASS Neo 3.15 with both 2 MiB SmallROM pairings and mismatched limits")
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
