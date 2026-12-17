#!/usr/bin/env python3
"""Execute FileManager's own PIC workers on native disposable MAME NOR."""

from pathlib import Path
import importlib.util
import json
import os
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]


def Import(name, path):
    sys.path.insert(0, str(path.parent))
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


fixture = Import("envelopes", HERE / "NativeFixture.py")
builder = Import("worker_builder", APP / "build-flash-worker.py")


def Build(out, model, driver=None, release=1):
    hardware = 1 if model == "as3000" else 2
    binary = builder.Build(out / "build", hardware=hardware)
    subprocess.run([sys.executable, APP / "build-dwn4.py", out / "build", "--slots", "--hardware", str(hardware)], check=True)
    prefix = str(ROOT / "toolchain/build/install/bin/m68k-elf-")
    flags = [
        f"-DFM_HARDWARE={hardware}",
        f"-DBOOTSTRAP_RELEASE={release}",
        "-mno-os3k-relax",
        "-mno-sep-data",
        "-mpcrel",
        "-m68000",
        "-Os",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-pic",
        "-fno-pie",
        "-fomit-frame-pointer",
        "-ffunction-sections",
        "-fdata-sections",
        "-I" + str(ROOT / "os3k"),
        "-fno-asynchronous-unwind-tables",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-I" + str(APP),
        "-I" + str(out / "build"),
    ]
    if model != "as3000":
        flags += ["-DNEO"]
    objects = []
    for name, source in [
        ("Driver", driver or HERE / "Driver.c"),
        ("Engine", APP / "FlashEngine.c"),
        ("Catalog", APP / "FlashCatalog.c"),
        ("Discovery", APP / "FirmwareDiscovery.c"),
        ("Install", APP / "BootstrapInstall.c"),
        ("Walk", APP / "AppletWalk.c"),
        ("Adapter", ROOT / "os3k/os3k_applet.c"),
        ("Syscall", ROOT / "os3k/syscall.c"),
    ]:
        obj = out / (name + ".o")
        objects.append(str(obj))
        subprocess.run([prefix + "gcc", *flags, "-c", str(source), "-o", str(obj)], check=True)
        if name == "Syscall":
            subprocess.run(
                [
                    prefix + "objcopy",
                    "--remove-section=.text.memcpy",
                    "--remove-section=.text.memset",
                    str(obj),
                ],
                check=True,
            )
    (out / "driver.lds").write_text(
        "SECTIONS { .text 0x24000 : SUBALIGN(2) { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
    )
    subprocess.run(
        [
            prefix + "ld",
            "--gc-sections",
            "-T",
            str(out / "driver.lds"),
            "-e",
            "Driver",
            *objects,
            subprocess.check_output([prefix + "gcc", "-print-libgcc-file-name"], text=True).strip(),
            "-o",
            str(out / "driver.elf"),
        ],
        check=True,
    )
    subprocess.run(
        [prefix + "objcopy", "-O", "binary", str(out / "driver.elf"), str(out / "driver.bin")],
        check=True,
    )
    assert (out / "driver.bin").stat().st_size < 0x8000
    return binary


def Main():
    with tempfile.TemporaryDirectory(prefix="fm-engine-") as temporary:
        for model in ["as3000", "neo"]:
            run = Path(temporary) / model
            c, nor, before = fixture.Prepare(run, model, "removed")
            Build(run, model)
            target, length = (0x7F0000, 0x10000) if model != "as3000" else (0x4A0000, 0x20000)
            script = run / "probe.lua"
            lua = script.read_text()
            lua = (
                "local driver="
                + json.dumps(str(run / "driver.bin"))
                + "\nlocal flashEnd="
                + str(0x400000 + c["size"])
                + "\nlocal target="
                + str(target)
                + "\nlocal length="
                + str(length)
                + "\n"
                + lua
            )
            probe = (HERE / "Probe.lua").read_text()
            lua = fixture.InsertProbe(lua, probe, "OnRegistered = Launch")
            script.write_text(lua)
            with (run / "mame.log").open("w") as log:
                result = subprocess.run(
                    fixture.Command(run, c, ROOT.parent / "mame/mame"),
                    cwd=run,
                    env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                    stdout=log,
                    stderr=subprocess.STDOUT,
                    timeout=60,
                )
            assert not result.returncode and (run / "engine-passed").exists(), (
                run / "mame.log"
            ).read_text(errors="replace")[-3000:]
            assert nor.read_bytes() == before, "collateral NOR changes or incomplete erase"
            print("PASS", model, (run / "engine-passed").read_text(), flush=True)


if __name__ == "__main__":
    Main()
