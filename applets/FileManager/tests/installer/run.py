#!/usr/bin/env python3
"""Execute the installer and original warm bootstrap on disposable MAME NOR."""

from pathlib import Path
import argparse
import contextlib
import importlib.util
import json
import os
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
sys.path.insert(0, str(APP / "tests/flash-engine"))
spec = importlib.util.spec_from_file_location("engine_native", APP / "tests/flash-engine/run.py")
engine = importlib.util.module_from_spec(spec)
spec.loader.exec_module(engine)
PROBE = r"""
local launched = false
local restarting = false
local function Launch()
    if launched then
        return
    end
    SupplyBattery()
    launched = true
    local f = assert(io.open(driver, "rb"))
    local b = f:read("*a")
    f:close()
    for i = 1, #b do
        mem:write_u8(0x24000 + i - 1, b:byte(i))
    end
    mem:write_u16(0x1f100, 0x46fc)
    mem:write_u16(0x1f102, 0x2000)
    mem:write_u16(0x1f104, 0x4ef9)
    mem:write_u32(0x1f106, 0x24000)
    cpu.state.PC.value = 0x1f100
end
local fault = nil
local writes = 0
local installFinished = false
local queryTrace = 0
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "installer-commands",
    function(a, data, mask)
        if not launched then
            return
        end
        if restarting then
            queryTrace = queryTrace + 1
            -- Neo's vendor warm path also emits four idempotent FFFF programs at
            -- its identity words, besides CFI/autoselect. Permit only those observed
            -- targets/data and read/ID commands; erase commands remain forbidden.
            local byte = (mask & 255 ~= 0) and (data & 255) or ((data >> 8) & 255)
            local identity = a >= 0x400418 and a <= 0x40041e and data == 0xffff
            local command = (a == 0x400aaa or a == 0x400554 or a == 0x4000aa or a == 0x400028)
                and (
                    byte == 0x98
                    or byte == 0xf0
                    or byte == 0xff
                    or byte == 0xaa
                    or byte == 0x55
                    or byte == 0x90
                    or (byte == 0xa0 and a == 0x400aaa)
                    or (byte == 0 and mask == 0xff00 and a == 0x400aaa)
                )
            if not identity and not command then
                fault = string.format(
                    "unexpected vendor warm write %x=%x mask=%x pc=%x",
                    a,
                    data,
                    mask,
                    cpu.state.PC.value
                )
            end
            return
        end
        if cpu.state.PC.value >= 0x400000 then
            fault = "flash command from ROM"
        end
        if cpu.state.SR.value & 0x700 ~= 0x700 then
            fault = "unmasked command"
        end
        local start = mem:read_u32(0x1f288)
        local hook = mem:read_u32(0x1f28c)
        local finish = mem:read_u32(0x1f294)
        local command = false
        for _, v in ipairs({ 0x400000, 0x400aaa, 0x400554, 0x4002aa, 0x400054, 0x4000aa }) do
            if a == v then
                command = true
            end
        end
        if not command and not (a >= start and a < finish) and not (a >= hook and a < hook + 4) then
            fault = string.format("unowned write %x", a)
        end
        writes = writes + 1
    end
)
taps[#taps + 1] = mem:install_write_tap(0x1f280, 0x1f283, "installer-result", function(a, data)
    if not launched or a ~= 0x1f282 or data ~= 4 then
        return
    end
    local n = mem:read_u32(0x1f284)
    if n ~= expectedCheck or fault then
        Save("failure", "installer check=" .. n .. " " .. tostring(fault))
        machine:exit()
        return
    end
    if expectedCheck == 5 and mem:read_u32(0x1f298) ~= expectedStatus then
        Save("failure", "unexpected status " .. string.format("%08x",mem:read_u32(0x1f298)))
        machine:exit()
        return
    end
    if expectedCheck ~= 0 then
        Save("installer-passed", "expected refusal " .. n)
        machine:exit()
        return
    end
    installFinished = true
end)
emu.register_frame_done(function()
    if installFinished then
        installFinished = false
        restarting = true
        -- Reenter the actual SmallROM handoff stub; it must run the installed
        -- bootstrap and the vendor warm path without initializing file RAM.
        local hook = mem:read_u32(0x1f28c)
        mem:write_u16(0x1f100, 0x2e7c)
        mem:write_u32(0x1f102, flashEnd == 0x500000 and 0x3fff0 or 0x7fff0)
        mem:write_u16(0x1f106, 0x4ef9)
        mem:write_u32(0x1f108, hook - 2)
        cpu.state.PC.value = 0x1f100
    elseif restarting and cpu.state.PC.value == idle then
        if fault then
            Save("failure", fault)
        else
            Save(
                "installer-passed",
                "installed, verified, reopened, native warm boot; commands=" .. writes
            )
        end
        machine:exit()
    end
end)
"""


def Execute(run, c, binary, nor, before, expectedCheck=0, status=-2, low=None):
    script = run / "probe.lua"
    lua = script.read_text()
    lua = engine.fixture.InsertProbe(lua, PROBE, "OnRegistered = Launch", battery=True)
    lua = (
        f"local expectedStatus={status & 0xFFFFFFFF}\n"
        + (f"local lowFrom={low}\n" if low is not None else "")
        + "local expectedCheck="
        + str(expectedCheck)
        + "\nlocal driver="
        + json.dumps(str(binary))
        + "\nlocal flashEnd="
        + str(0x400000 + c["size"])
        + "\n"
        + lua
    )
    script.write_text(lua)
    with (run / "mame.log").open("w") as log:
        result = subprocess.run(
            engine.fixture.Command(run, c, ROOT.parent / "mame/mame"),
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=70,
        )
    assert not result.returncode and (run / "installer-passed").exists(), (
        (run / "failure").read_text()
        if (run / "failure").exists()
        else (run / "mame.log").read_text()[-3000:]
    )
    after = nor.read_bytes()
    if low == 1:
        patch = c["patch"] - 0x400000
        assert after[patch : patch + 4] == before[patch : patch + 4]
    elif expectedCheck:
        assert after == before, "refusal changed NOR"
    else:
        smallEnd = 0x406000 if c["driver"] != "asma3k" else 0x404000
        trailer = struct.unpack_from(">8I", after, smallEnd - 0x400000 - 32)
        entry = trailer[3]
        patch = c["patch"] - 0x400000
        expected = bytearray(before)
        expected[entry - 0x400000 : smallEnd - 0x400000] = after[
            entry - 0x400000 : smallEnd - 0x400000
        ]
        expected[patch : patch + 4] = after[patch : patch + 4]
        assert after == expected, "collateral NOR changes"
        assert all((a & b) == b for a, b in zip(before, after)), (
            "installer attempted a zero-to-one transition"
        )
    return after


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", choices=["as3000", "neo", "neo1"])
    parser.add_argument("--case")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    with (
        contextlib.nullcontext(str(args.output))
        if args.output
        else tempfile.TemporaryDirectory(prefix="fm-installer-")
    ) as temporary:
        for model in [args.model] if args.model else ["as3000", "neo"]:
            root = Path(temporary) / model
            run = root / "complete"
            c, nor, before = engine.fixture.Prepare(run, model, "removed")
            engine.Build(run, model, HERE / "Driver.c")
            binary = run / "driver.bin"
            after = Execute(run, c, binary, nor, before)
            print("PASS", model, "complete installation and native warm boot", flush=True)
            end = (0x406000 if model != "as3000" else 0x404000) - 0x400000
            entry = struct.unpack_from(">I", after, end - 20)[0] - 0x400000
            cases = []
            for n in [1, 4, 14, 31]:
                cases.append(("receipt-" + str(n), None, n, 0))
            for n in [1, 64, 512, 1024, 1351]:
                cases.append(("body-" + str(n), n, 32, 0))
            cases += [
                ("body-conflict", 64, 32, 5),
                ("receipt-conflict", 64, 32, 2),
                ("workspace-occupied", None, 0, 4),
            ]
            for name, body, receipt, refusal in cases:
                if args.case and args.case != name:
                    continue
                run = root / name
                _, nor, _ = engine.fixture.Prepare(run, model, "removed")
                image = bytearray(before)
                if receipt:
                    image[end - 32 : end - 32 + receipt] = after[end - 32 : end - 32 + receipt]
                if body:
                    image[entry : entry + body] = after[entry : entry + body]
                if name == "body-conflict":
                    position = next(i for i in range(body) if after[entry + i])
                    image[entry + position] = 0
                if name == "receipt-conflict":
                    image[end - 1] ^= 1
                if name == "workspace-occupied":
                    for address in range(
                        0x480000 if model != "as3000" else 0x420000,
                        c["scratch"] + (0x10000 if model != "as3000" else 0x20000),
                        0x10000 if model != "as3000" else 0x20000,
                    ):
                        image[address - 0x400000] = 0
                nor.write_bytes(image)
                result = Execute(run, c, binary, nor, image, refusal)
                if not refusal:
                    assert result == after, "retry differs from uninterrupted installation"
                print("PASS", model, name, flush=True)


if __name__ == "__main__":
    Main()
