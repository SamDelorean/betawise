#!/usr/bin/env python3
"""Native vendor-service tests using bytes programmed by the real installer."""

from pathlib import Path
import importlib.util
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
sys.path.insert(0, str(APP / "tests/recovery"))


def Import(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


installer = Import("actual_installer", HERE / "run.py")
vendor = Import("native_vendor", APP / "tests/recovery/vendor.py")


def Main():
    with tempfile.TemporaryDirectory(prefix="fm-installed-vendor-") as temporary:
        images = {}
        for model in ["as3000", "neo"]:
            run = Path(temporary) / model
            c, nor, before = installer.engine.fixture.Prepare(run, model, "removed")
            installer.engine.Build(run, model, HERE / "Driver.c")
            images[model] = installer.Execute(run, c, run / "driver.bin", nor, before)
        original = vendor.Prepare

        def Prepare(run, model, hookValue=None, broken=False, usb=False):
            c, nor, _ = original(run, model, hookValue, broken, usb)
            image = bytearray(images[model])
            offset = c["patch"] - 0x400000
            image[offset : offset + 4] = (c["hook"] if hookValue is None else hookValue).to_bytes(
                4, "big"
            )
            if broken:
                image[c["hook"] - 0x400000 : c["hook"] - 0x400000 + 6] = b"\xff" * 6
            nor.write_bytes(image)
            # Production config deliberately has no observer RAM write. Observe
            # an executed stack store from the immutable entry instead of
            # changing that config or treating instruction prefetch as execution.
            script = run / "probe.lua"
            lua = script.read_text()
            ramEnd = 0x80000 if model == "neo" else 0x40000
            observer = """
taps[#taps+1]=mem:install_write_tap(%d,%d,'installed-bootstrap-stack',function()
 local pc=cpu.state.PC.value
 if pc>=stub and pc<stub+64 then boot=true end
end)
""" % (ramEnd - 0x2800, ramEnd - 1)
            # Observe the JSR's executed stack write. Its opcode immediately
            # follows the password routine and may be prefetched on a correct
            # password return, so instruction reads cannot prove execution.
            # AS3000 latches held keys before its first-frame soft reset;
            # observe that reset onward, not the input-latching startup.
            observer += """
local handoff = %d
taps[#taps + 1] = mem:install_write_tap(
    0x400,
    %d,
    'manual-handoff-call',
    function()
        local pc = cpu.state.PC.value
        if (neo or frame > 0) and pc >= handoff and pc <= handoff + 6 then
            Fail('manual service entry executed patched handoff')
        end
    end
)
""" % (c["patch"] - 2, ramEnd - 1)
            point = lua.index("emu.register_frame_done(")
            script.write_text(lua[:point] + observer + lua[point:])
            return c, nor, image

        vendor.Prepare = Prepare
        vendor.Main()


if __name__ == "__main__":
    Main()
