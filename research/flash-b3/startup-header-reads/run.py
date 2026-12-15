#!/usr/bin/env python3
"""Trace real warm startup with both native initialization markers intact."""

from pathlib import Path
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import argparse
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
fixturePath = ROOT / "applets/FileManager/tests/archive-envelopes/run.py"
sys.path.insert(0, str(fixturePath.parent))
spec = importlib.util.spec_from_file_location("envelopes", fixturePath)
fixture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fixture)


def Callback(run, slot):
    assembly = f""".text
.globl Entry
Entry:
 cmpi.l #0x18,4(%sp)
 bne Normal
 move.l (%a5),{0x1F020 + slot * 4}
 lea Entry(%pc),%a0
 move.l %a0,(%a5)
Normal:
 move.l #{slot},0x1f018
 move.l 4(%sp),0x1f010
 move.l (%a5),{0x1F030 + slot * 4}
 move.l #0x41524348,0x1f000
 move.l 12(%sp),%a0
 clr.l (%a0)
 rts
"""
    source = run / f"callback{slot}.S"
    source.write_text(assembly)
    obj = run / f"callback{slot}.o"
    elf = run / f"callback{slot}.elf"
    binary = run / f"callback{slot}.bin"
    subprocess.run(["m68k-linux-gnu-gcc", "-m68000", "-c", str(source), "-o", str(obj)], check=True)
    subprocess.run(
        ["m68k-linux-gnu-ld", "-Ttext=0", str(obj), "-o", str(elf)],
        check=True,
        stderr=subprocess.DEVNULL,
    )
    subprocess.run(["m68k-linux-gnu-objcopy", "-O", "binary", str(elf), str(binary)], check=True)
    code = binary.read_bytes()
    assert len(code) < 108
    return code


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", choices=["as3000", "neo", "both"], default="both")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="warm-header-reads-") as temporary:
        models = ["as3000", "neo"] if args.model == "both" else [args.model]
        cases = [
            (m, s, p)
            for m in models
            for s in [1, 2]
            for p in ["original", "prune", "keep", "erased", "reinit", "collision"]
            if p != "collision" or s == 2
        ]
        for model, slot, policy in cases:
            relocate = policy != "original"
            run = Path(temporary) / model / (str(slot) + "-" + policy)
            c, nor, before = fixture.Prepare(run, model, "removed")
            image = bytearray(before)
            # Each callback has 256 bytes of real A5 allocation and stores a
            # PC-relative ROM reference on INIT, analogous to a CRT fixup.
            for applet in [1, 2]:
                code = Callback(run, applet)
                base = c["target"] - 0x400000 + (512 if applet == 2 else 0)
                struct.pack_into(">I", image, base + 8, 256)
                image[base + 0x94 : base + 0x94 + len(code)] = code
            if relocate:
                base = c["target"] - 0x400000
                original = base + (512 if slot == 2 else 0)
                image[base + 1024 : base + 1280] = image[original : original + 256]
            nor.write_bytes(image)
            probe = run / "probe.lua"
            lua = probe.read_text()
            lua = "local selectedId=" + str(0xF102 if slot == 2 else 0xF100) + "\n" + lua
            lua = (
                "local relocate="
                + str(relocate).lower()
                + "\nlocal selectedSlot="
                + str(slot)
                + "\n"
                + lua
            )
            lua = "local policy=" + json.dumps(policy) + "\n" + lua
            lua = fixture.InsertProbe(lua, (HERE / "Trace.lua").read_text())
            probe.write_text(lua)
            with (run / "mame.log").open("w") as log:
                try:
                    result = subprocess.run(
                        fixture.fixture.Command(run, c, ROOT.parent / "mame/mame"),
                        cwd=run,
                        env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                        stdout=log,
                        stderr=subprocess.STDOUT,
                        timeout=30,
                    )
                except subprocess.TimeoutExpired:
                    print((run / "mame.log").read_text()[-3000:], flush=True)
                    raise
            assert result.returncode == 0 and (run / "trace.json").exists(), (
                run / "mame.log"
            ).read_text()[-3000:]
            assert nor.read_bytes() == image, "trace changed NOR"
            record = json.loads((run / "trace.json").read_text())
            assert record["focus"]
            if policy == "reinit":
                assert record["messages"].count(24) == 2, (
                    "both ordinary applets should receive INIT"
                )
            else:
                assert 24 not in record["messages"], "unexpected INIT"
            assert record["focus_slot"] == (1 if policy == "collision" else slot), (
                "unexpected startup target"
            )
            if policy == "prune":
                addresses = [int(v.split(":")[1], 16) for v in record["header_reads"]]
                assert addresses and all(
                    c["target"] + 1024 <= a < c["target"] + 1024 + 136 for a in addresses
                ), "consulted pruned/original header"
            print(model, slot, policy, json.dumps(record), flush=True)


if __name__ == "__main__":
    Main()
