#!/usr/bin/env python3
"""Native applet/allocator/flash round trips, with no physical-device access."""

from pathlib import Path
import argparse
import importlib.util
import json
import os
import subprocess
import struct
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
sys.path.insert(0, str(APP / "tests/flash-engine"))
spec = importlib.util.spec_from_file_location(
    "archive_fixture", APP / "tests/flash-engine/NativeFixture.py"
)
fixture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fixture)
CODEC_ENTRY = 0
PREFIX = str(ROOT / "toolchain/build/install/bin/m68k-elf-")


def Build(out, padding=2, *, platform):
    if platform == "neo1":
        platform = "neo"
    subprocess.run(["make", "-s", "-C", str(ROOT / "os3k")], check=True)
    subprocess.run(["make", "-s", "-C", str(APP), platform], check=True)
    subprocess.run(
        [
            PREFIX + "gcc",
            "-Os",
            "-ffunction-sections",
            "-fdata-sections",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-override-init",
            "-DFM_HARDWARE=" + ("1" if platform == "as3000" else "2"),
            "-DINSTALL_PADDING=" + str(padding),
            "-I" + str(ROOT / "os3k"),
            "-I" + str(ROOT / "os3k/build"),
            "-I" + str(APP),
            "-c",
            str(HERE / "Target.c"),
            "-o",
            str(out / "Target.o"),
        ],
        check=True,
    )
    names = [
        "AppletInstall",
        "Compaction",
        "DwnPrefix",
        "ArchiveCodec",
        "ArchiveInflate",
        "ArchiveRecord",
        "ArchiveStore",
        "ArchiveFiles",
        "UsbText",
        "ArchiveService",
        "ArchiveUI",
        "FlashEngine",
        "FlashCatalog",
        "FirmwareDiscovery",
        "BootstrapInstall",
        "AppletWalk",
        "UsbFiles",
        "UsbLayout",
    ]
    build = APP / "build" / platform
    objects = [str(out / "Target.o")] + [str(build / (name + ".o")) for name in names]
    elf = out / "Target.elf"
    image = out / "Target.OS3KApp"
    libgcc = subprocess.check_output(
        [PREFIX + "gcc", "-print-libgcc-file-name"], text=True
    ).strip()
    subprocess.run(
        [
            PREFIX + "ld",
            *objects,
            "--os3k",
            "--gc-sections",
            "--emit-relocs",
            "-static",
            "-T",
            str(ROOT / "os3k/os3k.lds"),
            "--start-group",
            str(ROOT / "os3k/build/libos3k.a"),
            libgcc,
            "--end-group",
            "-o",
            str(elf),
        ],
        check=True,
    )
    subprocess.run(
        [PREFIX + "objcopy", "-O", "binary", str(elf), str(image)], check=True
    )
    global CODEC_ENTRY
    symbols = subprocess.check_output([PREFIX + "nm", str(elf)], text=True)
    CODEC_ENTRY = next(
        int(line.split()[0], 16)
        for line in symbols.splitlines()
        if line.split()[-1] == "ArchiveCodecPrepare"
    )
    data = image.read_bytes()
    assert struct.unpack_from(">I", data, 4)[0] == len(data), (
        "native fixture has data outside its applet extent"
    )
    return data


def Prepare(run, model, image):
    c, nor, before = fixture.Prepare(run, model, "removed")
    before = bytearray(before)
    offset = c["target"] - 0x400000
    before[offset : offset + 0x2000] = b"\xff" * 0x2000
    before[offset : offset + len(image)] = image
    nor.write_bytes(before)
    lua = (
        (run / "probe.lua")
        .read_text()
        .replace(
            "local expected={" + str(c["target"]) + "," + str(c["target"] + 512) + "}",
            "local expected={" + str(c["target"]) + "}",
        )
    )
    (run / "native.lua").write_text(lua)
    return c, nor, before


def RawByte(i):
    x = 0x5132AB97
    for _ in range(i + 1):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
    return x & 255


def StoredSize(compressed):
    # Pinned stream sizes for the raw, repeated-byte and skewed fixtures.
    return [131072, 349, 389][compressed]


def RecordSize(compressed):
    return (136 + StoredSize(compressed) + 5) & ~1


def Execute(
    run,
    c,
    image,
    request=0xF0,
    cut=None,
    verifyOnly=False,
    ui=None,
    param=0,
    compressed=False,
):
    neo = c["driver"] == "asneo"
    ramEnd = 0x80000 if neo else 0x40000
    reserve = ramEnd - 0x2800
    recordStart = c["target"] + len(image)
    recordEnd = recordStart + RecordSize(compressed)
    cuts = {
        "data": (
            recordStart + 136 + 111,
            0 if compressed else RawByte(111 if neo else 110),
        ),
        "header": (recordStart + 12, 0),
        "footer": (recordEnd - 4, 0xFE if neo else 0xCA),
        "signature-first": (recordStart, 0xFF if neo else 0xC0),
        "signature-last": (recordStart + 2, 0xAD),
        "delete": (recordStart + 31, 0x7F),
    }
    address, value = cuts[cut] if cut else (0, 0)
    constants = dict(
        reserve=reserve,
        ramEnd=ramEnd,
        flashEnd=0x400000 + c["size"],
        bootstrap=0x40581A if neo else 0x403A96,
        smallEnd=0x406000 if neo else 0x404000,
        hookOperand=c["patch"],
        recordStart=recordStart,
        recordEnd=recordEnd,
        requestMessage=request,
        requestParam=1
        if request == 0xF1 and (run / "cut-mode").read_text() == "delete"
        else compressed
        if compressed and request == 0xF0
        else param,
        cutAddress=address,
        cutValue=value,
        cutName=cut or "",
        verifyOnly=verifyOnly,
        codecEntry=c["target"] + CODEC_ENTRY,
        lowStack=request == 0xF3 and param == 1,
    )
    lua = (
        (run / "native.lua")
        .read_text()
        .replace("Archive example", "Archive acceptance")
        .replace("0x1f000", hex(reserve))
    )
    if request == 0xF1:
        lua = lua.replace("local resume=false", "local resume=true")
    probe = (HERE / "Probe.lua").read_text()
    if ui:
        probe += "\nlocal uiRecipe=" + json.dumps(ui) + "\n"
        if neo:
            probe += (run / "ui-expected.lua").read_text()
        probe += (HERE / "UI.lua").read_text()
    callbacks = """
frameLimit = 36000
checkCanary = false
DriveKeyboard = function()
    return not fixtureStarted
end
RegistrationReady = function()
    return fixtureFinished
end
"""
    lua = fixture.InsertProbe(lua, probe, callbacks, battery=True)
    (run / "probe.lua").write_text(
        "".join("local " + k + "=" + json.dumps(v) + "\n" for k, v in constants.items())
        + lua
    )
    for name in ["passed", "failure", "cut"]:
        path = run / name
        if path.exists():
            path.unlink()
    with (run / "mame.log").open("w") as log:
        result = subprocess.run(
            fixture.Command(run, c, ROOT.parent / "mame/mame"),
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=150,
        )
    measured = set()
    for line in (run / "mame.log").read_text(errors="replace").splitlines():
        if "ARCHIVE-STACK " in line:
            measured.add(line.split("ARCHIVE-STACK ")[1].split()[0])
            print(c["driver"], line, flush=True)
    wanted = "cut" if cut else "passed"
    assert (
        not result.returncode
        and (run / wanted).exists()
        and not (run / "failure").exists()
    ), (
        (run / "failure").read_text(errors="replace")[:1000]
        if (run / "failure").exists()
        else (run / "mame.log").read_text(errors="replace")[-3000:]
    )

    if request == 0xEF:
        assert measured == {"gzip"}, measured
    if request == 0xF0 and not cut and not verifyOnly:
        assert measured == {"backup", "restore", "replace"}, measured
    if ui in ("backup", "browse"):
        assert measured == {"ui-" + ui}, measured


def CheckNOR(c, nor, before, image, complete, compressed=False):
    after = nor.read_bytes()
    smallEnd = (0x406000 if c["driver"] == "asneo" else 0x404000) - 0x400000
    trailer = struct.unpack_from(">8I", after, smallEnd - 32)
    entry = trailer[3] - 0x400000
    record = c["target"] - 0x400000 + len(image)
    size = RecordSize(compressed)
    if complete:
        assert (
            after[record : record + 4] == bytes.fromhex("c0ffeead")
            and after[record + 16] == 0xFE
            and after[record + 31] == 0x7F
            and struct.unpack_from(">I", after, record + 40)[0]
            == StoredSize(compressed)
        )
    expected = bytearray(before)
    for a, b in [
        (entry, smallEnd),
        (c["patch"] - 0x400000, c["patch"] - 0x400000 + 4),
        (record, record + size),
    ]:
        expected[a:b] = after[a:b]
    assert after == expected, (
        "collateral NOR changes (including disconnected legacy bytes)"
    )
    return after


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--model", choices=["as3000", "neo"])
    parser.add_argument("--compressed", action="store_true")
    parser.add_argument("--long-codes", action="store_true")
    parser.add_argument(
        "--case",
        choices=[
            "complete",
            "data",
            "header",
            "footer",
            "signature-first",
            "signature-last",
            "delete",
        ],
    )
    args = parser.parse_args()
    args.compressed = 2 if args.long_codes else int(args.compressed)
    import contextlib

    with (
        contextlib.nullcontext(str(args.output))
        if args.output
        else tempfile.TemporaryDirectory(prefix="fm-archive-native-")
    ) as temporary:
        root = Path(temporary)
        root.mkdir(parents=True, exist_ok=True)
        for model in [args.model] if args.model else ["as3000", "neo"]:
            image = Build(root, platform=model)
            for case in (
                [args.case]
                if args.case
                else [
                    "complete",
                    "data",
                    "header",
                    "footer",
                    "signature-first",
                    "signature-last",
                    "delete",
                ]
            ):
                run = root / model / case
                c, nor, before = Prepare(run, model, image)
                (run / "cut-mode").write_text(case)
                Execute(
                    run,
                    c,
                    image,
                    cut=None if case == "complete" else case,
                    compressed=args.compressed,
                )
                after = CheckNOR(
                    c,
                    nor,
                    before,
                    image,
                    case == "complete",
                    compressed=args.compressed,
                )
                if case != "complete":
                    Execute(run, c, image, request=0xF1, compressed=args.compressed)
                    assert nor.read_bytes() == after, "reopen verification changed NOR"
                if case == "complete":
                    for param in [0, 1, 2]:
                        Execute(
                            run,
                            c,
                            image,
                            request=0xF3,
                            param=param,
                            compressed=args.compressed,
                        )
                        assert nor.read_bytes() == after, (
                            "low-stack preflight changed NOR"
                        )
                    print(
                        "PASS",
                        model,
                        "low-stack preflight and retained file CRCs",
                        flush=True,
                    )
                # A true lost-RAM restart must still enumerate exactly the one
                # real applet and stop/skip the incomplete/disabled envelope.
                for ram in nor.parent.iterdir():
                    if ram != nor:
                        ram.unlink()
                Execute(run, c, image, verifyOnly=True, compressed=args.compressed)
                assert nor.read_bytes() == after, "cold enumeration changed NOR"
                print(
                    "PASS",
                    model,
                    case,
                    "native allocator, archive, retained source, cold scan and whole NOR",
                    flush=True,
                )


if __name__ == "__main__":
    Main()
