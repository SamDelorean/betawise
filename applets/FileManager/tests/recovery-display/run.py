#!/usr/bin/env python3
"""RAM-only recovery display, exact DDRAM/independent bitmap acceptance."""

from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
from PIL import Image

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
sys.path.insert(0, str(APP / "tests/flash-engine"))
import NativeFixture as fixture

sys.path.insert(0, str(ROOT / "tests/mame/asneo"))
from screen_bitmap import compare

prefix = str(ROOT / "toolchain/build/install/bin/m68k-elf-")
# Reviewed 5x7 column font. These screen references are authored before capture,
# independent of generated machine code or controller RAM.
font = dict(
    zip(
        " CDEFGINORTUV",
        [
            [0, 0, 0, 0, 0],
            [62, 65, 65, 65, 34],
            [127, 65, 65, 34, 28],
            [127, 73, 73, 73, 65],
            [127, 9, 9, 9, 1],
            [62, 65, 73, 73, 58],
            [0, 65, 127, 65, 0],
            [127, 4, 8, 16, 127],
            [62, 65, 65, 65, 62],
            [127, 9, 25, 41, 70],
            [1, 1, 127, 1, 1],
            [63, 64, 64, 64, 63],
            [31, 32, 64, 32, 31],
        ],
    )
)


def Reference(done):
    image = Image.new("1", (264, 64), 1)
    for y, text in [(8, "RECOVERING"), (16, "DO NOT TURN OFF")]:
        for n, char in enumerate(text):
            for x, col in enumerate(font[char]):
                for row in range(7):
                    if col >> row & 1:
                        image.putpixel((8 + n * 6 + x, y + row), 0)
    for x in range(8, 256):
        for y in range(32, 40):
            if x in [8, 255] or y in [32, 39] or (10 <= x < 10 + done * 122):
                image.putpixel((x, y), 0)
    return image


with tempfile.TemporaryDirectory(prefix="fm-recovery-display-") as temp:
    root = Path(temp)
    for model in ["as3000", "neo"]:
        folder = root / model
        c, nor, before = fixture.Prepare(folder, model, "removed")
        ramEnd = 0x80000 if model == "neo" else 0x40000
        address = ramEnd - 0x2000
        subprocess.run(
            [
                prefix + "gcc",
                "-m68000",
                "-mno-os3k-relax",
                "-mno-sep-data",
                "-mpcrel",
                "-Os",
                "-ffreestanding",
                "-fno-builtin",
                "-c",
                str(APP / "RecoveryDisplay.c"),
                "-o",
                str(folder / "Display.o"),
            ],
            check=True,
        )
        (folder / "Display.lds").write_text(
            "SECTIONS { .text "
            + str(address)
            + " : { *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
        )
        subprocess.run(
            [
                prefix + "ld",
                "-e",
                "RecoveryDisplay",
                "-T",
                str(folder / "Display.lds"),
                str(folder / "Display.o"),
                "-o",
                str(folder / "Display.elf"),
            ],
            check=True,
        )
        subprocess.run(
            [
                prefix + "objcopy",
                "-O",
                "binary",
                str(folder / "Display.elf"),
                str(folder / "Display.bin"),
            ],
            check=True,
        )
        symbols = subprocess.check_output(
            [prefix + "nm", str(folder / "Display.elf")], text=True
        ).splitlines()
        entry = int(next(x.split()[0] for x in symbols if x.endswith(" T RecoveryDisplay")), 16)
        lua = (folder / "probe.lua").read_text()
        callbacks = """
frameLimit = 3600
checkCanary = false
DriveKeyboard = function()
    return not displayStarted
end
RegistrationReady = function()
    return false
end
"""
        lua = fixture.InsertProbe(lua, (HERE / "Probe.lua").read_text(), callbacks)
        (folder / "probe.lua").write_text(
            "".join(
                "local " + k + "=" + json.dumps(v) + "\n"
                for k, v in dict(
                    ramEnd=ramEnd,
                    entry=entry,
                    displayAddress=address,
                    displayBinary=str(folder / "Display.bin"),
                ).items()
            )
            + lua
        )
        with (folder / "mame.log").open("w") as log:
            r = subprocess.run(
                fixture.Command(folder, c, ROOT.parent / "mame/mame"),
                cwd=folder,
                env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                stdout=log,
                stderr=subprocess.STDOUT,
                timeout=90,
            )
        assert not r.returncode and (folder / "passed").exists(), (
            (folder / "failure").read_text()
            if (folder / "failure").exists()
            else (folder / "mame.log").read_text()
        )
        assert nor.read_bytes() == before, "display wrote NOR"
        if model == "neo":
            for done in range(3):
                expected = folder / f"reference-{done}.png"
                Reference(done).save(expected)
                compare([folder / f"display-{done}.lcd.json"], expected, folder / f"compare-{done}")
        print(
            "PASS",
            model,
            "RAM-only recovery display: 0/half/full, cursor, exact pixels/DDRAM, unchanged NOR",
            flush=True,
        )
