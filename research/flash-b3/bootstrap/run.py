#!/usr/bin/env python3
"""MAME-only SmallROM bootstrap prototype. Never opens a physical USB device."""

from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import tempfile
import zlib
from build import Build

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
WS = ROOT.parent
MODELS = {
    "as3000": dict(
        driver="asma3k",
        size=0x100000,
        stub=0x403A96,
        hook=0x403F98,
        patch=0x400BDA,
        original=0x4FFF98,
        target=0x408000,
        length=0x18000,
        journal=0x480000,
        scratch=0x4A0000,
        directory=0xD82,
        initMarker=0x3568,
        idle=0x4D12C4,
        flash="flash_micron",
        full="Ghidra/Alphasmart 3000/SmartApplets/OS3KROM.OS3KOS",
        small="Ghidra/Alphasmart 3000/SmartApplets/SMALLOS3KROM.OS3KOS",
        word="mame/roms/asma3k/alphawordplus.os3kapp",
        fullHash="732dca63399d883071ce41cc07ad352fa19c506b7b8c307ace16d5c53e6f8708",
        smallHash="479adbe2f873da053046a749f95d2c86eeada23df442237a613b09e9780fd874",
    ),
    "neo": dict(
        driver="asneo",
        size=0x400000,
        stub=0x40581A,
        hook=0x405F98,
        patch=0x401440,
        original=0x46FF98,
        target=0x470000,
        length=0x10000,
        journal=0x7E0000,
        scratch=0x7F0000,
        directory=0xE0A,
        initMarker=0x35F8,
        idle=0x426758,
        flash="flashnv",
        full="Ghidra/Alphasmart Neo/SmartApplets/os3kneorom.os3kos",
        small="Ghidra/Alphasmart Neo/SmartApplets/smallos3kneorom.os3kos",
        word="Ghidra/Alphasmart Neo/SmartApplets/alphawordplus.os3kapp",
        fullHash="32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0",
        smallHash="6402c40878ba28747642ce474361b1596555b2a1f137db79c7ea8bb5b35a9523",
    ),
}

CASES = [
    "baseline",
    "recover",
    "torn-erase",
    "partial-program",
    "verified-pending",
    "partial-done",
    "done",
    "refuse-header",
    "refuse-source",
    "refuse-length",
    "refuse-target",
    "refuse-commit",
    "live-program-cut",
    "live-erase-cut",
    "live-commit-cut",
    "bad-capsule",
    "manual-vendor",
    "broken-hook-vendor",
    "hook-bitcuts",
]
RECOVER = {
    "partial-done",
    "recover",
    "torn-erase",
    "partial-program",
    "verified-pending",
    "live-program-cut",
    "live-erase-cut",
    "live-commit-cut",
}


def Prepare(run, model, case, build, imagePath=None):
    c = MODELS[model].copy()
    driver = c["driver"]
    (run / "roms" / driver).mkdir(parents=True)
    (run / "nvram" / driver).mkdir(parents=True)
    (run / "cfg").mkdir()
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
        rounded = (length + 1023) & ~1023
        count = rounded if model == "neo" else length
        flash[address - 0x400000 : address - 0x400000 + count] = full[source : source + count]
        source += count
    # SmallROM reads original loader files, while NVRAM supplies the prepatched
    # disposable device image. Never change the user's source packages.
    names = (
        ["smallos3kneorom.os3kos", "os3kneorom.os3kos"]
        if model == "neo"
        else ["smallos3krom.os3kos", "os3krom.os3kos"]
    )
    for name, data in zip(names, [small, full]):
        (run / "roms" / driver / name).write_bytes(data)
    image = bytearray(
        (imagePath or ROOT / "applets/FileManager/build/FileManager.OS3KApp").read_bytes()
    )
    image.extend(b"\xff" * (c["length"] - len(image)))
    struct.pack_into(">I", image, 4, len(image))
    image[-4:] = bytes.fromhex("cafefeed")
    target = c["target"] - 0x400000
    flash[target : target + len(image)] = image
    word = (WS / c["word"]).read_bytes()
    c["nextApplet"] = c["target"] + len(image)
    assert c["nextApplet"] + len(word) <= min(c["journal"], c["scratch"])
    flash[target + len(image) : target + len(image) + len(word)] = word
    # Only the first sector participates in this recovery transaction.
    image = image[: c["length"]]
    boot = (build / model / "bootstrap.bin").read_bytes()
    trampoline = (build / model / "trampoline.bin").read_bytes()
    for address, data in [(c["stub"], boot), (c["hook"], trampoline)]:
        offset = address - 0x400000
        assert flash[offset : offset + len(data)] == b"\xff" * len(data)
        flash[offset : offset + len(data)] = data
    offset = c["patch"] - 0x400000
    assert int.from_bytes(flash[offset : offset + 4], "big") == c["original"]
    assert c["original"] & c["hook"] == c["hook"]
    flash[offset : offset + 4] = c["hook"].to_bytes(4, "big")
    capsule = (build / model / "capsule.bin").read_bytes()
    j = c["journal"] - 0x400000
    s = c["scratch"] - 0x400000
    if case not in ("baseline", "manual-vendor", "broken-hook-vendor"):
        flash[s : s + len(image)] = image
        flash[j + 256 : j + 256 + len(capsule)] = capsule
        header = struct.pack(
            ">9I",
            0x46524A31,
            1 if model == "as3000" else 2,
            c["target"],
            c["length"],
            c["scratch"],
            zlib.crc32(image),
            0x20000,
            len(capsule),
            zlib.crc32(capsule),
        )
        record = header + struct.pack(">3I", zlib.crc32(header), 0x434F4D54, 0xFFFFFFFF)
        flash[j : j + 48] = record
        if case in ("recover", "live-program-cut", "live-commit-cut"):
            flash[target : target + len(image)] = b"\xff" * len(image)
        elif case in ("torn-erase", "live-erase-cut"):
            flash[target : target + len(image)] = bytes(
                b | (0xA5 if i % 3 else 0x5A) for i, b in enumerate(image)
            )
        elif case == "partial-program":
            prefix = 4097
            flash[target : target + len(image)] = b"\xff" * len(image)
            flash[target : target + prefix] = image[:prefix]
        elif case == "partial-done":
            struct.pack_into(">I", flash, j + 44, 0x0000FFFF)
        elif case == "done":
            struct.pack_into(">I", flash, j + 44, 0)
        elif case == "bad-capsule":
            flash[j + 256] ^= 1
        elif case == "refuse-header":
            flash[j + 36] ^= 1
        elif case == "refuse-source":
            flash[s + 100] ^= 1
        elif case == "refuse-length":
            struct.pack_into(">I", flash, j + 28, 8194)
            struct.pack_into(">I", flash, j + 36, zlib.crc32(flash[j : j + 36]))
        elif case == "refuse-target":
            struct.pack_into(">I", flash, j + 8, 0x400000)
            struct.pack_into(">I", flash, j + 36, zlib.crc32(flash[j : j + 36]))
        elif case == "refuse-commit":
            flash[j + 40] |= 0x80
    if case == "broken-hook-vendor":
        flash[c["hook"] - 0x400000 : c["hook"] - 0x400000 + 6] = b"\xff" * 6
    if model == "neo":
        (run / "cfg/asneo.cfg").write_text(
            '<mameconfig version="10"><system name="asneo"><input><port tag=":NOR_PROFILE" type="CONFIG" mask="1" defvalue="0" value="1" /></input></system></mameconfig>'
        )
    path = run / "nvram" / driver / c["flash"]
    path.write_bytes(flash)
    constants = {
        k: c[k]
        for k in [
            "stub",
            "hook",
            "target",
            "nextApplet",
            "length",
            "journal",
            "directory",
            "initMarker",
            "idle",
        ]
    }
    lua = "local out=" + json.dumps(str(run)) + "\nlocal neo=" + str(model == "neo").lower() + "\n"
    lua += (
        "local recovery="
        + str(case in RECOVER).lower()
        + "\nlocal updater="
        + str(
            case in ("bad-capsule", "manual-vendor", "broken-hook-vendor")
            or case.startswith("refuse-")
        ).lower()
        + "\nlocal manual="
        + str(case in ("manual-vendor", "broken-hook-vendor")).lower()
        + "\n"
    )
    lua += (
        "local cutMode="
        + json.dumps(case if case.startswith("live-") else "")
        + "\nlocal usbCase="
        + str(case in ("bad-capsule", "manual-vendor", "broken-hook-vendor")).lower()
        + "\n"
    )
    lua += "local lcdModule=" + json.dumps(str(ROOT / "tests/mame/asneo/NeoLCD.lua")) + "\n"
    lua += "local flashEnd=" + str(0x400000 + c["size"]) + "\n"
    lua += "".join(f"local {key}={value}\n" for key, value in constants.items())
    (run / "probe.lua").write_text(lua + (HERE / "Probe.lua").read_text())
    plugin = run / "plugins/fm_bootstrap"
    plugin.mkdir(parents=True)
    (plugin / "plugin.json").write_text(
        json.dumps(
            {
                "plugin": {
                    "name": "fm_bootstrap",
                    "description": "Disposable bootstrap qualification",
                    "version": "0.1",
                    "author": "BetaWise",
                    "type": "plugin",
                    "start": "false",
                }
            }
        )
    )
    (plugin / "init.lua").write_text(
        'local exports={name="fm_bootstrap"}\nfunction exports.startplugin()\n local loaded=false\n emu.register_prestart(function() if loaded then return end;loaded=true;dofile('
        + json.dumps(str(run / "probe.lua"))
        + ") end)\nend\nreturn exports\n"
    )
    return c, path, bytes(flash)


def Command(run, c, mame):
    return [
        str(mame),
        c["driver"],
        "-rompath",
        str(run / "roms") + ";" + str(WS / "mame/roms"),
        "-nvram_directory",
        str(run / "nvram"),
        "-cfg_directory",
        str(run / "cfg"),
        "-noreadconfig",
        "-video",
        "none",
        "-sound",
        "none",
        "-nothrottle",
        "-skip_gameinfo",
        "-seconds_to_run",
        "600",
        "-plugins",
        "-plugin",
        "fm_bootstrap",
        "-pluginspath",
        str(run / "plugins") + ";" + str(WS / "mame/plugins"),
    ]


def Run(run, model, case, build, mame):
    if case == "hook-bitcuts":
        c = MODELS[model]
        bits = [1 << i for i in range(32) if (c["original"] ^ c["hook"]) & (1 << i)]
        for mask in range(1 << len(bits)):
            folder = run / str(mask)
            c, path, before = Prepare(folder, model, "manual-vendor", build)
            flash = bytearray(before)
            value = c["original"]
            for i, bit in enumerate(bits):
                if mask & (1 << i):
                    value &= ~bit
            offset = c["patch"] - 0x400000
            flash[offset : offset + 4] = value.to_bytes(4, "big")
            path.write_bytes(flash)
            probe = folder / "probe.lua"
            lua = probe.read_text().replace("local usbCase=true", "local usbCase=false")
            probe.write_text(lua)
            cmd = Command(folder, c, mame)
            with (folder / "mame.log").open("w") as log:
                proc = subprocess.run(
                    cmd,
                    cwd=folder,
                    env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                    stdout=log,
                    stderr=subprocess.STDOUT,
                    timeout=30,
                )
            assert proc.returncode == 0 and (folder / "passed").exists(), (
                folder / "mame.log"
            ).read_text()[-2000:]
            assert path.read_bytes() == flash, "service entry modified NOR"
        print("PASS", model, case, 1 << len(bits), "monotonic operand combinations", flush=True)
        return
    c, path, before = Prepare(run, model, case, build)
    cmd = Command(run, c, mame)
    if case in ("bad-capsule", "manual-vendor", "broken-hook-vendor"):
        import asyncio
        from Vendor import Run as VendorRun

        async def BoundedVendor():
            async with asyncio.timeout(90):
                return await VendorRun(run, c, cmd, case != "bad-capsule")

        result = asyncio.run(BoundedVendor())
        expected = bytearray(before)
        if case == "bad-capsule":
            j = c["journal"] - 0x400000
            size = 0x20000 if model == "as3000" else 0x10000
            expected[j : j + size] = b"\xff" * size
        assert path.read_bytes() == expected, "vendor modified flash outside repair sector"
        print("PASS", model, case, result, flush=True)
        return
    with (run / "mame.log").open("w") as log:
        proc = subprocess.run(
            cmd,
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=120,
        )
    if (run / "cut").exists():
        snapshot = path.read_bytes()
        j = c["journal"] - 0x400000
        t = c["target"] - 0x400000
        assert snapshot[j + 40 : j + 48] == before[j + 40 : j + 48], "cut must precede completion"
        assert (
            snapshot[:t] == before[:t] and snapshot[t + c["length"] :] == before[t + c["length"] :]
        ), "collateral flash writes before cut"
        # New process: no saved CPU, flash mode, timer, stack or SRAM assumption.
        for ram in (run / "nvram" / c["driver"]).iterdir():
            if ram != path:
                ram.unlink()  # invoke the model's cold-RAM/reset-vector initializer
        probe = run / "probe.lua"
        text = probe.read_text()
        text = text.replace("local cutMode=" + json.dumps(case), 'local cutMode=""')
        probe.write_text(text)
        with (run / "resume.log").open("w") as log:
            proc = subprocess.run(
                cmd,
                cwd=run,
                env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                stdout=log,
                stderr=subprocess.STDOUT,
                timeout=120,
            )
    if (run / "failure").exists():
        raise AssertionError((run / "failure").read_text())
    assert proc.returncode == 0 and (run / "passed").exists(), (run / "mame.log").read_text()[
        -3000:
    ]
    after = path.read_bytes()
    expected = bytearray(before)
    if case in RECOVER:
        t = c["target"] - 0x400000
        s = c["scratch"] - 0x400000
        j = c["journal"] - 0x400000
        expected[t : t + c["length"]] = before[s : s + c["length"]]
        expected[j + 44 : j + 48] = b"\0" * 4
    assert after == expected, "unexpected flash bytes outside committed restoration"
    print("PASS", model, case, (run / "passed").read_text().strip(), flush=True)


def Main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path)
    p.add_argument("--model", choices=MODELS)
    p.add_argument("--mame", type=Path, default=WS / "mame/mame")
    p.add_argument("--no-build", action="store_true")
    p.add_argument("--case", choices=CASES)
    a = p.parse_args()
    if not a.no_build:
        subprocess.run(["make", "-s", "-C", str(ROOT / "os3k")], check=True)
        subprocess.run(["make", "-s", "-C", str(ROOT / "applets/FileManager")], check=True)
    with (
        tempfile.TemporaryDirectory(prefix="fm-bootstrap-")
        if not a.output
        else __import__("contextlib").nullcontext(str(a.output.resolve()))
    ) as temp:
        out = Path(temp)
        out.mkdir(exist_ok=True, parents=True)
        build = Build(out / "build")
        for model in [a.model] if a.model else MODELS:
            for case in [a.case] if a.case else CASES:
                Run(out / (model + "-" + case), model, case, build, a.mame.resolve())


if __name__ == "__main__":
    Main()
