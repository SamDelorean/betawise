"""Observe Neo 3.15 reset dispatch and the native applet ceiling."""

from pathlib import Path
import os
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent / "flash-engine"))
import NativeFixture as fixture

# Observe the stack write, since instruction prefetch alone is ambiguous.
probe = """
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local call, keys, frames = 0, {}, 0
local tap = mem:install_write_tap(0x400, 0x7ffff, "native-warm-call", function()
    local pc = cpu.state.PC.value
    for _, start in ipairs({0x401328, 0x40143e, 0x401486}) do
        if pc >= start and pc <= start + 6 then call = start end
    end
end)
if chord then
    for _, field in pairs(machine.ioport.ports[":ROW12"].fields) do
        if field.mask & 0x4c ~= 0 then
            field:set_value(1)
            keys[#keys + 1] = field
        end
    end
    assert(#keys == 3)
end
emu.register_frame_done(function()
    assert(tap)
    frames = frames + 1
    if call ~= 0 then
        for _, field in ipairs(keys) do field:clear_value() end
        keys = {}
        if mem:read_u32(0xe8a) == 0x470000 and mem:read_u32(0xe8e) >= 0x5f0000 then
            local result = assert(io.open("handoff", "w"))
            result:write(string.format("%x %x", call, mem:read_u32(0xe8e)))
            result:close()
            machine:exit()
        end
    end
    if frames > 2400 then machine:exit() end
end)
"""

with tempfile.TemporaryDirectory(prefix="neo-handoff-") as tmp:
    root = Path(tmp)
    for name, model, chord, hook, end in [
        ("new", "neo", False, 0x40143E, 0x800000),
        ("legacy", "neo1", False, 0x401328, 0x5F0000),
        ("updated", "neo1", False, 0x40143E, 0x600000),
        ("alternate", "neo1", True, 0x401486, 0x600000),
        ("fallback", "neo1", False, 0x401486, 0x600000),
        ("absent", "neo1", True, 0x40143E, 0x600000),
    ]:
        folder = root / name
        config, nor, image = fixture.Prepare(folder, model, "removed")
        if name == "new":
            modern = image[:0x6000]
        if model == "neo1" and name != "legacy":
            # Keep the AMD chip and its 2 MiB capacity, replace only SmallROM.
            image[:0x6000] = modern
            # Change the expected primary name or the supplied secondary name.
            if name == "fallback":
                image[0x54CA] ^= 1
            if name == "absent":
                image[0x1FFFC6] ^= 1
            nor.write_bytes(image)
        (folder / "probe.lua").write_text("local chord = " + str(chord).lower() + "\n" + probe)
        run = subprocess.run(
            fixture.Command(folder, config, fixture.WS / "mame/mame"),
            cwd=folder, env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60,
        )
        output = folder / "handoff"
        assert not run.returncode and output.exists(), (name, run.stdout[-1000:])
        observed = output.read_text()
        print(name, observed, flush=True)
        assert observed == f"{hook:x} {end:x}"
        assert nor.read_bytes() == image
