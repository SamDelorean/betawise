#!/usr/bin/env python3
"""Execute the actual PIC compaction capsule against disposable native NOR."""

from pathlib import Path
import importlib.util
import json
import os
import struct
import subprocess
import tempfile
from Plan import Make, CRC

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]


def Import(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


fixture = Import("native", APP / "tests/flash-engine/NativeFixture.py")
builder = Import("recovery_builder", APP / "build-recovery.py")


def Run(run, c, expected=0, cut=0):
    constants = dict(
        out=str(run),
        capsule=str(run / "build/Recovery.bin"),
        journal=c["journal"],
        flashEnd=0x400000 + c["size"],
        stack=0x7E000 if c["driver"] == "asneo" else 0x3E000,
        cutAt=cut,
        expectedResult=expected & 0xFFFFFFFF,
    )
    lua = (run / "native.lua").read_text()
    callbacks = """
frameLimit = 36000
local MarkerReady = RegistrationReady
RegistrationReady = function()
    return not launched and MarkerReady()
end
OnRegistered = Launch
"""
    lua = fixture.InsertProbe(lua, (HERE / "Probe.lua").read_text(), callbacks)
    (run / "probe.lua").write_text(
        "".join("local " + k + "=" + json.dumps(v) + "\n" for k, v in constants.items()) + lua
    )
    with (run / "mame.log").open("w") as log:
        r = subprocess.run(
            fixture.Command(run, c, ROOT.parent / "mame/mame"),
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=60,
        )
    assert not r.returncode and (run / ("cut" if cut else "passed")).exists(), (
        (run / "failure").read_text()
        if (run / "failure").exists()
        else (run / "mame.log").read_text()[-4000:]
    )


def Main():
    with tempfile.TemporaryDirectory(prefix="fm-recovery-") as temp:
        for model in ["as3000", "neo"]:
            run = Path(temp) / model
            c, nor, before = fixture.Prepare(run, model, "removed")
            (run / "native.lua").write_text((run / "probe.lua").read_text())
            cap = builder.Build(run / "build").read_bytes()
            unit = 0x10000 if model == "neo" else 0x20000
            # Two adjacent sectors move down one sector. Later source remains
            # untouched by the earlier destination; scratch is reused once.
            target = 0x480000 if model == "neo" else 0x408000
            first = bytes((i * 13 + 7) & 255 for i in range(1103))
            second = bytes((i * 19 + 3) & 255 for i in range(2501))
            source0 = 0x4A0000 if model == "neo" else 0x440000
            source1 = 0x4B0000 if model == "neo" else 0x444000
            before[source0 - 0x400000 : source0 - 0x400000 + len(first)] = first
            before[source1 - 0x400000 : source1 - 0x400000 + len(second)] = second
            journal, plan, images = Make(
                model,
                cap,
                [
                    (target, unit if model == "neo" else 0x18000, [(source0, 3, first)]),
                    (target + unit if model == "neo" else 0x420000, unit, [(source1, 17, second)]),
                ],
            )
            c = {**c, "journal": journal}
            offset = journal - 0x400000
            before[offset : offset + len(plan)] = plan
            nor.write_bytes(before)
            Run(run, c)
            after = nor.read_bytes()
            for address, image, _, _ in images:
                assert after[address - 0x400000 : address - 0x400000 + len(image)] == image, (
                    "destination mismatch"
                )
            assert struct.unpack_from(">I", after, offset + 24)[0] == 0, "transaction not complete"
            assert struct.unpack_from(">I", after, offset + 28)[0] == 0x3FFFFFFF, (
                "peer retirement not committed"
            )
            # Completed replay is tested through SmallROM in the next layer.
            print("PASS", model, "two-sector compaction and scratch reuse", flush=True)


if __name__ == "__main__":
    Main()
