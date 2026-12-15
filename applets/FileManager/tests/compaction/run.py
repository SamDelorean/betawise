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

fixture = archive.fixture


def Execute(folder, c, stage, cutName="", resuming=False, journal=False, action=0, limit=False):
    neo = c["driver"] == "asneo"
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
        cut="",
        resume=not stage,
        timing=False,
        gateEnd=0,
        sector=0x480000 if neo else 0x420000,
        reserve=ramEnd - 0x2800,
        ramEnd=ramEnd,
        flashEnd=0x400000 + c["size"],
        bank0=0x7D0000 if neo else 0x460000,
        bank1=0x7E0000 if neo else 0x480000,
        scratch=0x7F0000 if neo else 0x4A0000,
        unit=0x10000 if neo else 0x20000,
        poolBegin=c["target"],
        bootstrap=0x405A96 if neo else 0x403A96,
        smallEnd=0x406000 if neo else 0x404000,
        hookOperand=c["patch"],
        stage=stage,
        cutName=cutName,
        resuming=resuming,
        journal=journal,
        action=action,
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
    lua = fixture.InsertProbe(lua, (HERE / "Probe.lua").read_text(), callbacks)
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
    p.add_argument("--model", choices=["as3000", "neo"])
    p.add_argument("--output", type=Path)
    p.add_argument("--all-cuts", action="store_true")
    p.add_argument("--action", type=int, choices=[0, 1, 2], default=0)
    p.add_argument("--case", action="append")
    args = p.parse_args()
    with (
        contextlib.nullcontext(str(args.output))
        if args.output
        else tempfile.TemporaryDirectory(prefix="fm-compaction-")
    ) as temporary:
        root = Path(temporary)
        root.mkdir(parents=True, exist_ok=True)
        image = archive.Build(root)
        for model in [args.model] if args.model else ["as3000", "neo"]:
            folder = root / model
            c, nor, initial = fixture.Prepare(folder, model, "removed")
            before = bytearray(initial)
            begin = c["target"] - 0x400000
            dummy = fixture.Header(size=512, flags=0xFE000000, ident=0xE123)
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
                    "plan-body",
                    "capsule",
                    "commit",
                    "scratch-erase",
                    "scratch-data",
                    "prepared",
                    "target-erase",
                    "target-data",
                    "applied",
                    "done",
                    "handoff",
                ]
            for case in cases:
                if args.case and case not in args.case:
                    continue
                shutil.rmtree(folder / "nvram")
                shutil.copytree(snapshot, folder / "nvram")
                if case != "complete":
                    Execute(folder, c, False, case, action=args.action)
                Execute(folder, c, False, resuming=case != "complete", action=args.action)
                after = nor.read_bytes()
                expected = bytearray(baseline)
                unit = 0x10000 if model == "neo" else 0x20000
                end = ((cursor - 0x400000 + unit - 1) // unit) * unit + 0x400000
                expected[begin : end - 0x400000] = b"\xff" * (end - 0x400000 - begin)
                packed = b"".join(retained)
                expected[begin : begin + len(packed)] = packed
                if args.action:
                    a = begin + len(packed)
                    size = struct.unpack_from(">I", after, a + 4)[0]
                    assert (
                        struct.unpack_from(">I", after, a)[0] == 0xC0FFEEAD
                        and struct.unpack_from(">H", after, a + 20)[0] == 0xF100
                    )
                    assert (
                        struct.unpack_from(">I", after, a + 36)[0] == 65539
                        and struct.unpack_from(">I", after, a + 52)[0] == 3
                    )
                    expected[a : a + size] = after[a : a + size]
                bank1 = 0x7E0000 if model == "neo" else 0x480000
                scratch = 0x7F0000 if model == "neo" else 0x4A0000
                for a, b in [(bank1, bank1 + unit), (scratch, scratch + unit)]:
                    expected[a - 0x400000 : b - 0x400000] = after[a - 0x400000 : b - 0x400000]
                assert after == expected, "collateral NOR change or incorrect byte packing"
                print(
                    "PASS",
                    model,
                    case,
                    "self-relocation, archive packing, native file preservation and whole NOR",
                    flush=True,
                )


if __name__ == "__main__":
    Main()
