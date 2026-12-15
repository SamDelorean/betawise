#!/usr/bin/env python3
"""Disposable native-scanner experiments; no physical-device installation."""

from pathlib import Path
import argparse
import hashlib
import importlib.util
import json
import os
import struct
import subprocess
import tempfile
from Envelope import Encode, Check

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
WS = ROOT.parent
spec = importlib.util.spec_from_file_location(
    "fixture", ROOT / "research/flash-b3/bootstrap/run.py"
)
import sys

sys.path.insert(0, str(Path(spec.origin).parent))
sys.path.insert(0, str(HERE.parent / "flash-engine"))
from NativeFixture import InsertProbe
fixture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fixture)


def Header(size=256, flags=0xFF000000, ram=0, ident=0xF100):
    image = bytearray(b"\xff" * size)
    struct.pack_into(">5IHBB", image, 0, 0xC0FFEEAD, size, ram, 0, flags, ident, 1, 0)
    image[0x18:0x3C] = b"Archive example.md".ljust(36, b"\0")
    image[0x3C:0x40] = bytes([1, 0, ord("a"), 1])
    image[0x40:0x7C] = bytes(range(60))
    struct.pack_into(">6I", image, 0x7C, 0, 0, 0x94, 0, 1, 2)
    # Callback records execution. No SDK, A5 allocation or filesystem writes.
    code = bytes.fromhex("23fc415243480001f000206f000c42904e75")
    image[0x94 : 0x94 + len(code)] = code
    image[-4:] = bytes.fromhex("cafefeed")
    return image


def RecoveryShim(run, model, c, gateEnd):
    flags = [
        "-m68000",
        "-msoft-float",
        "-Os",
        "-ffreestanding",
        "-fno-builtin",
        "-mpcrel",
        "-fno-pie",
        "-fomit-frame-pointer",
        "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables",
        "-Wall",
        "-Wextra",
        "-Werror",
    ]
    if model == "neo":
        flags += ["-DNEO"]
    subprocess.run(
        [
            "m68k-linux-gnu-gcc",
            *flags,
            "-c",
            str(HERE / "RecoverGate.c"),
            "-o",
            str(run / "worker.o"),
        ],
        check=True,
    )
    (run / "worker.ld").write_text(
        "SECTIONS { .text 0 : SUBALIGN(2) { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }"
    )
    subprocess.run(
        [
            "m68k-linux-gnu-ld",
            "-T",
            str(run / "worker.ld"),
            "--emit-relocs",
            str(run / "worker.o"),
            "-o",
            str(run / "worker.elf"),
        ],
        check=True,
    )
    relocations = subprocess.check_output(
        ["m68k-linux-gnu-objdump", "-r", str(run / "worker.elf")], text=True
    )
    assert "R_68K_32" not in relocations and "R_68K_16 " not in relocations, relocations
    subprocess.run(
        [
            "m68k-linux-gnu-objcopy",
            "-O",
            "binary",
            str(run / "worker.elf"),
            str(run / "worker.bin"),
        ],
        check=True,
    )
    worker = (run / "worker.bin").read_bytes()
    assert len(worker) % 2 == 0 and len(worker) < 8192
    warm = 0x410082 if model == "neo" else 0x4C007A
    assembly = f'''.text
.globl Entry
Entry:
 move.l 4(%sp),0x1f010
 addq.l #1,0x1f014
 cmpi.l #0x18,4(%sp)
 bne Normal
 cmpi.l #0xcafefeed,{gateEnd - 4}
 beq Normal
 clr.w {c["initMarker"]}
 clr.b {0x3DFA if model == "neo" else 0x3D6A}
 move.l #0x52414d21,0x1e000
 move.w #0x2700,%sr
 lea Worker(%pc),%a0
 move.l %a5,%a1
 move.w #{len(worker) // 2 - 1},%d0
Copy:
 move.w (%a0)+,(%a1)+
 dbra %d0,Copy
 jsr (%a5)
 tst.l %d0
 bne Failed
 jsr {0x4130FC if model == "neo" else 0x4C3038}
 clr.w {c["initMarker"]}
 jmp {warm}
Failed:
 bra Failed
Normal:
 cmpi.l #0x18,4(%sp)
 bne Reply
 move.l #0x41524348,0x1f000
Reply:
 move.l 12(%sp),%a0
 clr.l (%a0)
 rts
.balign 2
Worker:
.incbin "{run / "worker.bin"}"
'''
    (run / "shim.S").write_text(assembly)
    subprocess.run(
        ["m68k-linux-gnu-gcc", "-m68000", "-c", str(run / "shim.S"), "-o", str(run / "shim.o")],
        check=True,
    )
    subprocess.run(
        ["m68k-linux-gnu-ld", "-Ttext=0", str(run / "shim.o"), "-o", str(run / "shim.elf")],
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    subprocess.run(
        ["m68k-linux-gnu-objcopy", "-O", "binary", str(run / "shim.elf"), str(run / "shim.bin")],
        check=True,
    )
    blob = (run / "shim.bin").read_bytes()
    size = (0x94 + len(blob) + 7) & ~3
    image = Header(size=size, ram=8192)
    image[0x94 : 0x94 + len(blob)] = blob
    return image


def Prepare(run, model, case):
    c = fixture.MODELS[model]
    driver = c["driver"]
    for folder in [run / "roms" / driver, run / "nvram" / driver, run / "cfg"]:
        folder.mkdir(parents=True)
    small = (WS / c["small"]).read_bytes()
    full = (WS / c["full"]).read_bytes()
    assert hashlib.sha256(small).hexdigest() == c["smallHash"]
    assert hashlib.sha256(full).hexdigest() == c["fullHash"]
    flash = bytearray(b"\xff" * c["size"])
    flash[: len(small)] = small
    source = 0
    for off in range(0x50, 0x70, 8):
        address, length = struct.unpack_from(">II", full, off)
        if address == length == 0:
            break
        count = (length + 1023) & ~1023 if model == "neo" else length
        flash[address - 0x400000 : address - 0x400000 + count] = full[source : source + count]
        source += count
    names = (
        ["smallos3kneorom.os3kos", "os3kneorom.os3kos"]
        if model == "neo"
        else ["smallos3krom.os3kos", "os3krom.os3kos"]
    )
    for name, data in zip(names, [small, full]):
        (run / "roms" / driver / name).write_bytes(data)
    begin = c["target"]
    images = [Header()]
    expected = [begin]
    gateEnd = begin + (0x38000 if model == "as3000" else 0x20000)
    repair = case.startswith("gate-repair")
    if repair:
        images = [RecoveryShim(run, model, c, gateEnd)]
    envelope = Header(flags=0xFE000000)
    if case in ("no-callback-code", "outside-entry"):
        envelope = Header(size=176, flags=0xFE000000)[:140]
        struct.pack_into(">I", envelope, 4, 140)
        struct.pack_into(">I", envelope, 0x84, 0x88)
        envelope[0x88:] = bytes.fromhex("cafefeed")
        if case == "outside-entry":
            struct.pack_into(">I", envelope, 0x84, 0x1000)
    if case == "compact-header":
        envelope = Header(size=148, flags=0xFE000000)
        struct.pack_into(">I", envelope, 0x84, 0x88)
        envelope[0x88:0x90] = bytes.fromhex("206f000c42904e75")
        envelope[0x90:] = bytes.fromhex("cafefeed")
    if case == "hidden":
        envelope = Header(flags=0xFF000001)
    elif case == "huge-ram":
        envelope = Header(flags=0xFE000000, ram=0x7FFFFFFF)
    elif case == "bad-entry":
        struct.pack_into(">I", envelope, 0x84, 0)
    elif case == "bad-footer":
        envelope[-6:] = b"\0" * 6
    elif case == "metadata":
        # Poison fields not read by the generic validator or removed filter.
        struct.pack_into(">I", envelope, 0x0C, 0xDEADBEEF)
        envelope[0x16:0x18] = b"\xff\xff"
        struct.pack_into(">II", envelope, 0x7C, 0xDEADBEEF, 0xFFFFFFFF)
    elif case == "footer-minus-six":
        envelope[-6:] = bytes.fromhex("cafefeedffff")
    if case.startswith("gate-"):
        envelope = Header(size=gateEnd - begin - len(images[0]), flags=0xFE000000)
        if case != "gate-open":
            envelope[-6:] = b"\0" * 6
        images.append(envelope)
        if case == "gate-closed":
            # Valid magic but odd size: reaching this would be unsafe.
            tail = Header()
            struct.pack_into(">I", tail, 4, 255)
        else:
            tail = Header(ident=0xF102)
        images.append(tail)
        if case == "gate-open" or repair:
            expected.append(gateEnd)
    else:
        copies = (
            3840
            if case == "scan-3840"
            else 0
            if case == "scan-0"
            else 40
            if case == "many-removed"
            else 1
        )
        if case == "scan-3840":
            envelope = Header(size=176, flags=0xFE000000)
        if case == "archive-file":
            envelope = Encode(
                "A long filename for the original applet script.py",
                b'print("hello")\n',
                0x1234,
                7,
                0xAB,
            )
        images += [envelope] * copies
        images.append(Header(ident=0xF102))
        if case == "hidden":
            expected.append(begin + 256)
        if case not in ("huge-ram", "bad-entry", "bad-footer"):
            expected.append(begin + len(images[0]) + len(envelope) * copies)
    cursor = begin - 0x400000
    for image in images:
        flash[cursor : cursor + len(image)] = image
        cursor += len(image)
    # Never patch SmallROM, firmware, or vendor boot vectors in this experiment.
    assert flash[: len(small)] == small
    if model == "neo":
        (run / "cfg/asneo.cfg").write_text(
            '<mameconfig version="10"><system name="asneo"><input><port tag=":NOR_PROFILE" type="CONFIG" mask="1" defvalue="0" value="1" /></input></system></mameconfig>'
        )
    path = run / "nvram" / driver / c["flash"]
    path.write_bytes(flash)
    constants = dict(
        out=str(run),
        neo=model == "neo",
        directory=c["directory"],
        idle=c["idle"],
        initMarker=c["initMarker"],
        expected=expected,
        lcdModule=str(ROOT / "tests/mame/asneo/NeoLCD.lua"),
        forbidden=gateEnd if case == "gate-closed" or repair else 0,
        repair=repair,
        cut=case.removeprefix("gate-repair-") if repair else "",
        resume=False,
        timing=case.startswith("scan-"),
        gateEnd=gateEnd,
        sector=0x480000 if model == "neo" else 0x420000,
    )
    lua = "".join("local " + k + "=" + json.dumps(v) + "\n" for k, v in constants.items())
    # JSON lists are not Lua tables.
    lua = lua.replace(json.dumps(expected), "{" + ",".join(map(str, expected)) + "}")
    (run / "probe.lua").write_text(lua + (HERE.parent / "flash-engine/NativeBoot.lua").read_text())
    plugin = run / "plugins/fm_bootstrap"
    plugin.mkdir(parents=True)
    (plugin / "plugin.json").write_text(
        json.dumps(
            {
                "plugin": {
                    "name": "fm_bootstrap",
                    "description": "Native scanner experiment",
                    "version": "0.1",
                    "author": "BetaWise",
                    "type": "plugin",
                    "start": "false",
                }
            }
        )
    )
    (plugin / "init.lua").write_text(
        'local exports={name="fm_bootstrap"}\nfunction exports.startplugin()\nlocal loaded=false\nemu.register_prestart(function() if loaded then return end;loaded=true;dofile('
        + json.dumps(str(run / "probe.lua"))
        + ") end)\nend\nreturn exports\n"
    )
    return c, path, flash


def Main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--model", choices=["as3000", "neo", "both"], default="both")
    p.add_argument("--case", action="append")
    args = p.parse_args()
    Check()
    cases = args.case or [
        "removed",
        "hidden",
        "huge-ram",
        "bad-entry",
        "bad-footer",
        "metadata",
        "footer-minus-six",
        "many-removed",
        "archive-file",
        "gate-closed",
        "gate-open",
        "gate-repair",
        "gate-repair-erase",
        "gate-repair-program",
        "compact-header",
        "scan-0",
        "scan-3840",
        "no-callback-code",
    ]
    with tempfile.TemporaryDirectory(prefix="fm-envelopes-") as temp:
        for model in ["as3000", "neo"] if args.model == "both" else [args.model]:
            for case in cases:
                run = Path(temp) / model / case
                c, path, before = Prepare(run, model, case)
                with (run / "mame.log").open("w") as log:
                    result = subprocess.run(
                        fixture.Command(run, c, WS / "mame/mame"),
                        cwd=run,
                        env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                        stdout=log,
                        stderr=subprocess.STDOUT,
                        timeout=90,
                    )
                interrupted = (run / "cut").exists()
                if interrupted:
                    probe = run / "probe.lua"
                    probe.write_text(
                        probe.read_text()
                        .replace(
                            'local cut="' + case.removeprefix("gate-repair-") + '"', 'local cut=""'
                        )
                        .replace("local resume=false", "local resume=true")
                    )
                    # Retain SRAM as well as NOR. This is not the SmallROM updater.
                    with (run / "restart.log").open("w") as log:
                        result = subprocess.run(
                            fixture.Command(run, c, WS / "mame/mame"),
                            cwd=run,
                            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                            stdout=log,
                            stderr=subprocess.STDOUT,
                            timeout=90,
                        )
                    assert (run / "passed").exists(), (run / "restart.log").read_text()[-4000:]
                assert result.returncode == 0 and (run / "passed").exists(), (
                    run / "mame.log"
                ).read_text()[-4000:]
                after = path.read_bytes()
                if case.startswith("gate-repair"):
                    end = (0x440000 if model == "as3000" else 0x490000) - 0x400000
                    start = (0x420000 if model == "as3000" else 0x480000) - 0x400000
                    before[start:end] = b"\xff" * (end - start)
                    before[end - 4 : end] = bytes.fromhex("cafefeed")
                    assert interrupted == (case != "gate-repair"), (run / "mame.log").read_text()[
                        -4000:
                    ]
                assert after == before, [
                    (hex(i + 0x400000), a, b)
                    for i, (a, b) in enumerate(zip(after, before))
                    if a != b
                ][:24]
                print("PASS", model, case, (run / "passed").read_text(), flush=True)


if __name__ == "__main__":
    Main()
