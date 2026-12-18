#!/usr/bin/env python3
"""Native direct-flash installation, replacement and retained-file acceptance."""

from pathlib import Path
import argparse
import contextlib
import importlib.util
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
spec = importlib.util.spec_from_file_location("archive_run", APP / "tests/archive/run.py")
archive = importlib.util.module_from_spec(spec)
spec.loader.exec_module(archive)
sys.path.insert(0, str(APP / "tests"))
from AppletFixtures import Image


def Execute(
    folder, c, phase, payload, oldSize, newSize, cutName="", destination=0, normalized=False
):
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
        cut="",
        resume=phase != "setup",
        timing=False,
        gateEnd=0,
        reserve=ramEnd - 0x2800,
        ramEnd=ramEnd,
        flashEnd=0x400000 + c["size"],
        poolBegin=c["target"],
        scratch=c["scratch"],
        unit=0x10000 if neo else 0x20000,
        cutName=cutName,
        destination=destination,
        normalized=normalized,
        append=struct.unpack_from(">H", payload.read_bytes(), 20)[0] == 0xB123,
        phaseName=phase,
        payload=str(payload),
        oldSize=oldSize,
        newSize=newSize,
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
    lua = archive.fixture.InsertProbe(
        lua, (HERE / "Probe.lua").read_text(), callbacks, battery=True
    )
    (folder / "probe.lua").write_text(
        "".join(
            "local " + k + "=" + ("{}" if v == [] else json.dumps(v)) + "\n"
            for k, v in constants.items()
        )
        + lua
    )
    for name in ["passed", "failure", "cut"]:
        (folder / name).unlink(missing_ok=True)
    with (folder / "mame.log").open("w") as log:
        r = subprocess.run(
            archive.fixture.Command(folder, c, ROOT.parent / "mame/mame"),
            cwd=folder,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=240,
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
    p.add_argument("--case", choices=["append", "grow", "shrink", "boundary"])
    p.add_argument("--output", type=Path)
    p.add_argument("--all-cuts", action="store_true")
    p.add_argument("--cut", action="append")
    args = p.parse_args()
    with (
        contextlib.nullcontext(str(args.output))
        if args.output
        else tempfile.TemporaryDirectory(prefix="fm-install-")
    ) as temporary:
        root = Path(temporary)
        root.mkdir(parents=True, exist_ok=True)
        for model in [args.model] if args.model else ["as3000", "neo"]:
            variants = {}
            for padding in [2, 16384, 32768]:
                build = root / (model + "-" + str(padding))
                build.mkdir()
                variants[padding] = archive.Build(build, padding, platform=model)
            for case in [args.case] if args.case else ["append", "grow", "shrink", "boundary"]:
                folder = root / (model + "-" + case)
                old = variants[16384 if case == "shrink" else 2]
                c, nor, initial = archive.fixture.Prepare(folder, model, "removed")
                before = bytearray(initial)
                off = c["target"] - 0x400000
                before[off : off + 0x2000] = b"\xff" * 0x2000
                before[off : off + len(old)] = old
                if case == "boundary":
                    desired = 0x49FFFE if model != "as3000" else 0x43FFFE
                    pad = desired - (c["target"] + len(old) + 2 * archive.RecordSize(1))
                    dummy = archive.fixture.Header(size=pad, flags=0xFE000000, ident=0xE123)
                    before[off + len(old) : off + len(old) + pad] = dummy
                nor.write_bytes(before)
                incoming = variants[32768 if case in ["grow", "boundary"] else 2]
                if case == "append":
                    incoming = bytearray(variants[2])
                    struct.pack_into(">H", incoming, 20, 0xB123)
                    size = 240 * 1024 if model == "as3000" else 1024 * 1024
                    incoming.extend(bytes((i * 17 + 3) & 255 for i in range(size - len(incoming))))
                    struct.pack_into(">I", incoming, 4, size)
                    incoming[-4:] = bytes.fromhex("cafefeed")
                    incoming = bytes(incoming)
                path = folder / "incoming.OS3KApp"
                path.write_bytes(incoming)
                Execute(folder, c, "setup", path, len(old), len(incoming))
                baseline = nor.read_bytes()
                cursor = c["target"] - 0x400000
                while struct.unpack_from(">I", baseline, cursor)[0] == 0xC0FFEEAD:
                    cursor += struct.unpack_from(">I", baseline, cursor + 4)[0]
                staged = root / (model + "-" + case + "-staged")
                shutil.copytree(folder / "nvram", staged)
                Execute(folder, c, "upload", path, len(old), len(incoming))
                uploaded = nor.read_bytes()
                committed = root / (model + "-" + case + "-committed")
                shutil.copytree(folder / "nvram", committed)
                if case == "boundary":
                    assert (0x400000 + cursor) & 0xFFFF == 0xFFFE
                assert (
                    uploaded[cursor : cursor + 4] == b"\xff" * 4
                    and uploaded[cursor + 4 : cursor + len(incoming)] == incoming[4:]
                )
                Execute(folder, c, "restart", path, len(old), len(incoming))
                after = nor.read_bytes()
                expected = bytearray(baseline)
                expected[cursor : cursor + len(incoming)] = incoming
                if case != "append":
                    expected[off + 16] = 254
                assert after == expected, (
                    "non-header collateral NOR changes or incorrect streaming payload"
                )
                print(
                    "PASS",
                    model,
                    case,
                    "direct flash, publication, native restart, current files/archives/clipboard and whole NOR",
                    flush=True,
                )
                if args.all_cuts:
                    for cutName in [
                        "upload-header",
                        "upload-data",
                        "upload-footer",
                        "descriptor",
                        "recycle",
                        "commit",
                        "activate",
                        "scratch-data",
                        "target-erase",
                        "target-data",
                    ]:
                        if args.cut and cutName not in args.cut:
                            continue
                        pre = cutName.startswith("upload-") or cutName in ["descriptor", "commit", "recycle"]
                        shutil.rmtree(folder / "nvram")
                        shutil.copytree(staged if pre else committed, folder / "nvram")
                        Execute(
                            folder,
                            c,
                            "upload" if pre else "restart",
                            path,
                            len(old),
                            len(incoming),
                            cutName,
                            0x400000 + cursor,
                        )
                        cutFlash = nor.read_bytes()
                        if cutName == "recycle":
                            # Activation sample is durable but commitment is absent.
                            assert cutFlash[off + 328 : off + 330] == b"\x80\x00"
                            assert cutFlash[off + 334 : off + 336] == b"\xff\xff"
                            # Lose power while staging the repair. Both an
                            # orphan and dirty scratch must be recognized.
                            Execute(folder, c, "recycle", path, len(old), len(incoming), "scratch-data")
                            scratch = c["scratch"] - 0x400000
                            partial = nor.read_bytes()
                            assert partial[:scratch] == cutFlash[:scratch]
                            assert partial[scratch:] != cutFlash[scratch:]
                            Execute(folder, c, "recycle", path, len(old), len(incoming))
                            repaired = bytearray(cutFlash)
                            repaired[off + 256 : off + 336] = b"\xff" * 80
                            assert nor.read_bytes() == repaired
                            Execute(folder, c, "compact", path, len(old), len(incoming))
                            packed = bytearray(baseline)
                            live = cursor - archive.RecordSize(1)
                            start = off + len(old)
                            packed[start:cursor] = b"\xff" * (cursor - start)
                            packed[start : start + cursor - live] = baseline[live:cursor]
                            assert nor.read_bytes() == packed
                            print("PASS", model, case, "abandoned activation and compaction", flush=True)
                            continue
                        published = (
                            cutFlash[off + 334 : off + 336]
                            == (b"\x00\x00" if model != "as3000" else b"\x00\xff")
                            or not pre
                        )
                        Execute(
                            folder,
                            c,
                            "restart" if published else "abandoned",
                            path,
                            len(old),
                            len(incoming),
                            normalized=cutName in ["descriptor", "commit"],
                        )
                        recovered = nor.read_bytes()
                        if published:
                            assert recovered == after, (
                                "cut recovery differs from uninterrupted activation"
                            )
                        else:
                            assert recovered == cutFlash, (
                                "abandoned upload mutated NOR during ordinary boot"
                            )
                            assert (
                                recovered[off : off + 256] == old[:256]
                                and recovered[off + 336 : off + len(old)] == old[336:]
                            )
                            assert recovered[cursor : cursor + 4] == b"\xff" * 4
                        print(
                            "PASS",
                            model,
                            case,
                            cutName,
                            "resumed activation" if published else "invisible abandoned upload",
                            flush=True,
                        )


if __name__ == "__main__":
    Main()
