"""Boot the original Neo SmallROM with System 3.15 on disposable AMD flash."""
import ctypes as C
import runpy
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "applets/FileManager/tests/flash-engine"))
import NativeFixture as fixture

PROBE = """
local stages = {0x401328, 0x5fff98, 0x410082, 0x4130fc}
local stage = 0
for i, address in ipairs(stages) do
    taps[#taps+1] = mem:install_read_tap(address, address+1, "boot-" .. i, function()
        if stage == i-1 then stage = i end
    end)
end
function OnRegistered(found)
    local function word(a) return mem:read_u32(a) end
    print(string.format("stage=%d selector=%d applets=%x..%x system=%x", stage,
        mem:read_u8(0x41a), word(0xe8a), word(0xe8e), word(directory)))
    assert(stage == #stages and mem:read_u8(0x41a) == 2)
    assert(word(0xe8a) == 0x470000 and word(0xe8e) == 0x5f0000)
    assert(word(directory) == 0x410000 + word(0x410048))
    Save("passed", "mixed boot")
    machine:exit()
end
"""


def check_discovery(image, ram):
    # Use the production discovery routines and the actual post-boot RAM.
    test = ROOT / "applets/FileManager/tests/installer/check-discovery.py"
    env = runpy.run_path(str(test))
    code = env["code"]
    put = env["Put"]
    put(0, ram)
    put(0x400000, image)
    identity = env["Identity"]()
    assert code.FlashCatalogLegacy(1, 0x2249, 2, 0, 0x80000, C.byref(identity)) == 0
    device = C.byref(identity.device)
    layout = env["Firmware"]()
    assert code.FirmwareDiscover(device, 0xe0a, C.byref(layout))
    assert (layout.hookOperand, layout.original) == (0x40132a, 0x5fff98)
    # Corrupt each copy, descriptor, or pool boundary in the host copy only.
    for address, value in [(0x46ff98, 0), (0x5fff98, 0), (0x410060, 0x5ff800),
                           (0x410064, 0x200), (0x410068, 1), (0xe8e, 0x600000),
                           (0x40132a, 0x5fff96)]:
        original = bytes(env["memory"][address:address + 4])
        env["U32"](address, value)
        assert not code.FirmwareDiscover(device, 0xe0a, C.byref(layout)), hex(address)
        put(address, original)
    assert code.FirmwareDiscover(device, 0xe0a, C.byref(layout))
    assert (layout.applets.begin, layout.applets.end) == (0x470000, 0x5f0000)
    workspace = env["Workspace"]()
    assert code.BootstrapWorkspaceFind(device, C.byref(layout), 0x470300, C.byref(workspace))
    assert (workspace.scratch, workspace.end) == (0x5e0000, 0x5f0000)
    print("PASS external handoff verified, damaged layouts refused, scratch at 5e0000")


def main():
    with tempfile.TemporaryDirectory() as temporary:
        run = Path(temporary)
        config, flash, image = fixture.Prepare(run, "neo1", "removed")
        script = run / "probe.lua"
        script.write_text(fixture.InsertProbe(script.read_text(), PROBE))
        cmd = fixture.Command(run, config, ROOT.parent / "mame/mame")
        # The three scanner fixtures occupy 0x300 bytes. Crossing the
        # native end by one word must fail even if the area looks erased.
        overflow = run / "overflow.os3kapp"
        overflow.write_bytes(fixture.Header(0x180000 - 0x300 + 2, ident=0xA123))
        cmd.extend(["-applet", str(overflow), "-log"])
        subprocess.run(cmd, cwd=run, env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                       timeout=45, check=True)
        assert (run / "passed").read_text() == "mixed boot"
        assert "applet too large to fit" in (run / "error.log").read_text()
        assert flash.read_bytes() == image
        check_discovery(image, flash.with_name("ramnv").read_bytes())
        print("PASS 2 MiB Neo, 2005 SmallROM, 3.15 scanner and callbacks, unchanged flash")


if __name__ == "__main__":
    main()
