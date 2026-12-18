#!/usr/bin/env python3
"""Qualify the production publisher and self-relocation on disposable NOR."""

from pathlib import Path
import argparse
import contextlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
sys.path.insert(0, str(APP / "tests/archive"))
import run as archive

sys.path.insert(0, str(APP / "tests"))
from ArchiveFixtures import Record

fixture = archive.fixture


def Execute(folder, c, stage, cutName="", resuming=False, limit=False, committed=False):
    neo = c["driver"] != "asma3k"
    ramEnd = 0x80000 if neo else 0x40000
    constants = dict(
        out=str(folder),
        neo=neo,
        directory=c["directory"],
        idle=c["idle"],
        initMarker=c["initMarker"],
        expected=[],
        lcdModule=str(ROOT / "tests/mame/asneo/NeoLCD.lua"),
        forbidden=0,
        repair=False,
        recycle=c.get("recycle", False),
        cut="",
        resume=not stage,
        timing=False,
        gateEnd=0,
        sector=0x480000 if neo else 0x420000,
        reserve=ramEnd - 0x2800,
        ramEnd=ramEnd,
        nativeEnd=0x5F0000 if c["driver"] == "asneo1" else 0x800000,
        flashEnd=0x400000 + c["size"],
        scratch=c["scratch"],
        unit=0x10000 if neo else 0x20000,
        poolBegin=c["target"],
        bootstrap=0x40581A if neo else 0x403A96,
        smallEnd=0x406000 if neo else 0x404000,
        hookOperand=c["patch"],
        stage=stage,
        stationary=c.get("stationary", False),
        cutName=cutName,
        resuming=resuming,
        committed=committed,
        limit=limit,
    )
    lua = (APP / "tests/flash-engine/NativeBoot.lua").read_text()
    lua = lua.replace("Archive example", "Archive acceptance")
    callbacks = """
frameLimit = 36000
checkCanary = false
DriveKeyboard = function()
    return not started
end
RegistrationReady = function()
    return false
end
"""
    lua = fixture.InsertProbe(lua, (HERE / "Probe.lua").read_text(), callbacks, battery=True)
    script = (
        "".join(
            "local " + k + "=" + ("{}" if v == [] else json.dumps(v)) + "\n"
            for k, v in constants.items()
        )
        + lua
    )
    (folder / "probe.lua").write_text(script)
    for name in ["passed", "failure", "cut"]:
        if (folder / name).exists():
            (folder / name).unlink()
    with (folder / "mame.log").open("w") as log:
        r = subprocess.run(
            fixture.Command(folder, c, ROOT.parent / "mame/mame"),
            cwd=folder,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=180,
        )
    assert (
        not r.returncode
        and (folder / ("cut" if cutName else "passed")).exists()
        and not (folder / "failure").exists()
    ), (
        (folder / "failure").read_text()
        if (folder / "failure").exists()
        else (folder / "mame.log").read_text()[-3000:]
    )


def Main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--model", choices=["as3000", "neo", "neo1"])
    p.add_argument("--output", type=Path)
    p.add_argument("--stationary", action="store_true")
    p.add_argument("--all-cuts", action="store_true")
    p.add_argument("--case", action="append")
    args = p.parse_args()
    with (
        contextlib.nullcontext(str(args.output))
        if args.output
        else tempfile.TemporaryDirectory(prefix="fm-compaction-")
    ) as temporary:
        root = Path(temporary)
        root.mkdir(parents=True, exist_ok=True)
        for model in [args.model] if args.model else ["as3000", "neo"]:
            image = archive.Build(root, platform=model)
            folder = root / model
            c, nor, initial = fixture.Prepare(folder, model, "removed")
            before = bytearray(initial)
            begin = c["target"] - 0x400000
            dummy = fixture.Header(size=512, flags=0xFE000000, ident=0xE123)
            c["stationary"] = args.stationary
            if args.stationary:
                before[begin : begin + len(image)] = image
            else:
                before[begin : begin + 512] = dummy
                before[begin + 512 : begin + 512 + len(image)] = image
            nor.write_bytes(before)
            Execute(folder, c, True)
            baseline = nor.read_bytes()
            # Independent retention/packing oracle, authored from wire fields.
            cursor = c["target"]
            retained = []
            while struct.unpack_from(">I", baseline, cursor - 0x400000)[0] == 0xC0FFEEAD:
                off = cursor - 0x400000
                size = struct.unpack_from(">I", baseline, off + 4)[0]
                kind = struct.unpack_from(">H", baseline, off + 20)[0]
                assert baseline[off + size - 4 : off + size] == bytes.fromhex("cafefeed")
                if baseline[off + 16] == 255 or (kind == 0xF100 and baseline[off + 31] == 255):
                    retained.append(baseline[off : off + size])
                cursor += size
            snapshot = root / (model + "-staged")
            shutil.copytree(folder / "nvram", snapshot)
            cases = ["complete"]
            if args.all_cuts:
                cases += [
                    "descriptor",
                    "retry",
                    "recycle",
                    "recycle-cut",
                    "commit",
                    "cleanup",
                    "scratch-data",
                    "target-erase",
                    "target-data",
                    "gzip-size",
                    "gzip-data",
                ]
            for case in cases:
                if args.case and case not in args.case:
                    continue
                shutil.rmtree(folder / "nvram")
                shutil.copytree(snapshot, folder / "nvram")
                if case == "retry":
                    # Cut the original publication and interrupt the next
                    # attempt farther into the same uncommitted descriptor.
                    Execute(folder, c, False, "descriptor")
                if case in ("recycle", "recycle-cut"):
                    # Interrupt a real publication. Appending another removed
                    # archive changes oldEnd and requires a zero-to-one edit.
                    Execute(folder, c, False, "retry")
                    changed = bytearray(nor.read_bytes())
                    site = begin + (0 if args.stationary else 512) + 256
                    tail = cursor - 0x400000
                    removed = Record(3, "Discarded", b"new version", deleted=True)
                    changed[tail : tail + len(removed)] = removed
                    oldEnd = struct.unpack_from(">I", changed, site + 4)[0]
                    assert (tail + len(removed) - begin) & ~oldEnd
                    nor.write_bytes(changed)
                    c["recycle"] = True
                    Execute(folder, c, False, "scratch-data")
                    scratch = c["scratch"] - 0x400000
                    partial = nor.read_bytes()
                    assert partial[:scratch] == changed[:scratch]
                    assert partial[scratch:] != changed[scratch:]
                    if case == "recycle-cut":
                        # Lose the pending plan during the original sector erase.
                        Execute(folder, c, False, "target-erase")
                        Execute(folder, c, False, committed=True)
                        changed[site : site + 80] = b"\xff" * 80
                        assert nor.read_bytes() == changed
                    c["recycle"] = False
                if case == "cleanup":
                    # No descriptor survives retirement. Simulate arbitrary
                    # residue, then interrupt the confirmed cleanup itself.
                    dirty = bytearray(baseline)
                    offset = c["scratch"] - 0x400000
                    dirty[offset : offset + 512] = b"\xa5" * 512
                    nor.write_bytes(dirty)
                cut = "complete" if case in ("recycle", "recycle-cut") else case
                if case in ("gzip-size", "gzip-data"):
                    # Interrupt recovery of an upload with no footer or signature.
                    dirty = bytearray(baseline)
                    tail = cursor - 0x400000
                    assert dirty[tail : tail + 400] == b"\xff" * 400
                    if case == "gzip-size":
                        struct.pack_into(">I", dirty, tail + 4, 0x0000FFFF)
                    else:
                        struct.pack_into(">II", dirty, tail + 4, 400, 0)
                        dirty[tail + 136 : tail + 264] = b"\x1f\x8b\x08" + bytes(125)
                    nor.write_bytes(dirty)
                    cut = "target-erase"
                if cut != "complete":
                    Execute(folder, c, False, cut)
                if case == "cleanup":
                    dirty[offset : offset + 256] = b"\xff" * 256
                    nor.write_bytes(dirty)
                if case in ("descriptor", "retry"):
                    site = begin + (0 if args.stationary else 512) + 256
                    partial = nor.read_bytes()
                    assert partial[site:site + 4] == b"Dwn4"
                    assert partial[site + 78:site + 80] == b"\xff\xff"
                    assert partial[:site] == baseline[:site]
                    assert partial[site + 78:] == baseline[site + 78:]
                Execute(
                    folder, c, False, resuming=cut != "complete",
                    committed=cut in ("scratch-data", "target-erase", "target-data"),
                )
                after = nor.read_bytes()
                expected = bytearray(baseline)
                unit = 0x10000 if model != "as3000" else 0x20000
                end = ((cursor - 0x400000 + unit - 1) // unit) * unit + 0x400000
                expected[begin : end - 0x400000] = b"\xff" * (end - 0x400000 - begin)
                packed = b"".join(retained)
                expected[begin : begin + len(packed)] = packed
                assert after == expected, "collateral NOR change or incorrect byte packing"
                print(
                    "PASS",
                    model,
                    case,
                    "stationary applets and retained RAM" if args.stationary else "self-relocation",
                    "archive packing, native file preservation and whole NOR",
                    flush=True,
                )


if __name__ == "__main__":
    Main()
