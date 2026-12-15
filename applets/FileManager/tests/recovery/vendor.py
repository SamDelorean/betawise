#!/usr/bin/env python3
"""Native service-key/updater access with configured or torn normal hook."""

from pathlib import Path
import argparse
import asyncio
import json
import os
import subprocess
import tempfile
from boot import fixture, BuildBoot
from Vendor import Run as VendorRun

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]


def Prepare(run, model, hookValue=None, broken=False, usb=False):
    c, nor, before = fixture.Prepare(run, model, "removed")
    out = run / "build"
    out.mkdir()
    stub, hook, blob = BuildBoot(out, model)
    for address, data in [(stub, blob), (hook, bytes.fromhex("4ef9") + stub.to_bytes(4, "big"))]:
        o = address - 0x400000
        assert before[o : o + len(data)] == b"\xff" * len(data)
        before[o : o + len(data)] = data
    o = c["patch"] - 0x400000
    before[o : o + 4] = (hook if hookValue is None else hookValue).to_bytes(4, "big")
    if broken:
        before[hook - 0x400000 : hook - 0x400000 + 6] = b"\xff" * 6
    nor.write_bytes(before)
    values = dict(
        out=str(run),
        neo=model == "neo",
        updater=True,
        manual=True,
        usbCase=usb,
        recovery=False,
        cutMode="",
        lcdModule=str(ROOT / "tests/mame/asneo/NeoLCD.lua"),
        flashEnd=0x400000 + c["size"],
        stub=stub,
        hook=hook,
        target=c["target"],
        length=512,
        journal=c["journal"],
        directory=c["directory"],
        initMarker=c["initMarker"],
        idle=c["idle"],
    )
    lua = (HERE / "VendorProbe.lua").read_text()
    observer = (0x80000 if model == "neo" else 0x40000) - 0x2800 + 0x290
    lua = lua.replace("0x1f290", hex(observer)).replace("0x1f293", hex(observer + 3))
    (run / "probe.lua").write_text(
        "".join("local " + k + "=" + json.dumps(v) + "\n" for k, v in values.items()) + lua
    )
    return c, nor, before


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mame", type=Path, default=ROOT.parent / "mame/mame")
    parser.add_argument("--usb", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="fm-vendor-entry-") as temporary:
        for model in ["as3000", "neo"]:
            base = fixture.MODELS[model]
            bits = [1 << i for i in range(32) if (base["original"] ^ base["hook"]) & (1 << i)]
            cases = (
                [("native-usb", base["hook"], False), ("broken-normal-hook", base["hook"], True)]
                if args.usb
                else [
                    (
                        "bit-pattern-" + str(mask),
                        base["original"]
                        & ~sum(bit for i, bit in enumerate(bits) if mask & (1 << i)),
                        False,
                    )
                    for mask in range(1 << len(bits))
                ]
            )
            for name, value, broken in cases:
                run = Path(temporary) / model / name
                c, nor, before = Prepare(run, model, value, broken, args.usb)
                cmd = fixture.Command(run, c, args.mame)
                if args.usb:

                    async def Execute():
                        async with asyncio.timeout(90):
                            return await VendorRun(run, c, cmd, manual=broken)

                    info = asyncio.run(Execute())
                    print("PASS", model, name, info, flush=True)
                else:
                    with (run / "mame.log").open("w") as log:
                        result = subprocess.run(
                            cmd,
                            cwd=run,
                            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                            stdout=log,
                            stderr=subprocess.STDOUT,
                            timeout=30,
                        )
                    assert not result.returncode and (run / "passed").exists(), (
                        run / "mame.log"
                    ).read_text()[-3000:]
                assert nor.read_bytes() == before, "vendor path changed collateral NOR"
            print("PASS", model, len(cases), "native vendor cases", flush=True)


if __name__ == "__main__":
    Main()
