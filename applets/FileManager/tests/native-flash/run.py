#!/usr/bin/env python3
"""Private FileManager/native-ROM qualification. Disposable MAME only."""

from pathlib import Path
import argparse
import concurrent.futures
import importlib.util
import json
import os
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
BOOT = ROOT / "research/flash-b3/bootstrap"
sys.path.insert(0, str(BOOT))
spec = importlib.util.spec_from_file_location("bootstrap_fixture", BOOT / "run.py")
fixture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fixture)
CASES = {
    "query": 0,
    "rewrite": 1,
    "outside": 2,
    "odd": 3,
    "needs-erase": 4,
    "no-cookie": 5,
    "raw-unsupported": 6,
    "unsupported": 14,
    "program-drop": 7,
    "erase-stuck": 8,
    "cross-boundary": 2,
    "odd-length": 3,
    "odd-destination": 3,
    "flash-source": 3,
    "body-mismatch": 13,
    "cut-erase": 9,
    "cut-program": 10,
    "cut-commit": 11,
    "bad-cfi": 12,
    "program-status": 15,
    "program-timeout": 16,
    "geometry-boundary": 17,
    "stuck-busy-return": 18,
}


def Build(out):
    subprocess.run(["make", "-s", "-C", str(ROOT / "os3k")], check=True)
    subprocess.run(["make", "-s", "-C", str(ROOT / "applets/FileManager")], check=True)
    subprocess.run(
        [sys.executable, str(ROOT / "research/flash-b3/audit-native-callers.py")], check=True
    )
    build = fixture.Build(out / "bootstrap")
    prefix = str(ROOT / "toolchain/build/install/bin/m68k-elf-")
    for model, c in fixture.MODELS.items():
        folder = out / model
        folder.mkdir(exist_ok=True)
        capsule = (build / model / "capsule.bin").read_bytes()
        full = (fixture.WS / c["full"]).read_bytes()
        base = 0x410000 if model == "neo" else 0x4C0000
        program, end = (0x412D1A, 0x41307A) if model == "neo" else (0x4C2B06, 0x4C2FEE)
        header = f"#define CAPSULE_LENGTH {len(capsule)}u\n#define CAPSULE_CRC {zlib.crc32(capsule)}u\n#define ROM_PROGRAM {program}u\n#define ROM_CODE_LENGTH {end - program}u\n#define ROM_CODE_CRC {zlib.crc32(full[program - base : end - base])}u\n"
        (folder / "Manifest.h").write_text(header)
        flags = [
            "-m68000",
            "-msoft-float",
            "-Os",
            "-ffreestanding",
            "-fno-builtin",
            "-fno-pic",
            "-fno-pie",
            "-fomit-frame-pointer",
            "-fno-stack-protector",
            "-fno-asynchronous-unwind-tables",
            "--param=min-pagesize=0",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I" + str(BOOT),
            "-I" + str(folder),
        ]
        if model == "neo":
            flags += ["-DNEO"]
        subprocess.run(
            [
                "m68k-linux-gnu-gcc",
                *flags,
                "-c",
                str(HERE / "Driver.c"),
                "-o",
                str(folder / "Driver.o"),
            ],
            check=True,
        )
        (folder / "Driver.ld").write_text(
            "SECTIONS { .text 0x24000 : SUBALIGN(2) { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }"
        )
        subprocess.run(
            [
                "m68k-linux-gnu-ld",
                "-T",
                str(folder / "Driver.ld"),
                "-e",
                "NativeDriver",
                str(folder / "Driver.o"),
                "-o",
                str(folder / "Driver.elf"),
            ],
            check=True,
        )
        subprocess.run(
            [
                "m68k-linux-gnu-objcopy",
                "-O",
                "binary",
                str(folder / "Driver.elf"),
                str(folder / "Driver.bin"),
            ],
            check=True,
        )
        driver = (folder / "Driver.bin").read_bytes()
        assert len(driver) < 8192
        (folder / "Driver.inc").write_text(",".join(map(str, driver)))
        source = (ROOT / "applets/FileManager/FileManager.c").read_text()
        needle = "void ProcessMessage(Message_e message, uint32_t param, uint32_t* status) {"
        assert source.count(needle) == 1
        source = source.replace(
            needle,
            "void NativeFlashPrototypeDispatch(uint32_t,uint32_t*);\n"
            + needle
            + "\n    if((uint32_t)message == 0x010000F0) {\n        NativeFlashPrototypeDispatch(param, status);\n        return;\n    }",
        )
        (folder / "FileManager.c").write_text(source)
        for name, path in [
            ("FileManager", folder / "FileManager.c"),
            ("Adapter", HERE / "Adapter.c"),
        ]:
            subprocess.run(
                [
                    prefix + "gcc",
                    "-Os",
                    "-DFM_HARDWARE=" + ("1" if model == "as3000" else "2"),
                    "-ffunction-sections",
                    "-fdata-sections",
                    "-I" + str(ROOT / "os3k"),
                    "-I" + str(ROOT / "os3k/build"),
                    "-I" + str(ROOT / "applets/FileManager"),
                    "-I" + str(folder),
                    "-c",
                    str(path),
                    "-o",
                    str(folder / (name + ".o")),
                ],
                check=True,
            )
        objects = [folder / "FileManager.o", folder / "Adapter.o"]
        applet = ROOT / "applets/FileManager"
        names = subprocess.check_output(
            [
                "make",
                "-s",
                "--no-print-directory",
                "-C",
                str(applet),
                "PLATFORM=" + model,
                "--eval=print-native-objects: ; @echo $(OBJ)",
                "print-native-objects",
            ],
            text=True,
        ).split()
        assert names.count(f"build/{model}/FileManager.o") == 1
        objects.extend(applet / name for name in names if name != f"build/{model}/FileManager.o")
        libgcc = subprocess.check_output(
            [prefix + "gcc", "-print-libgcc-file-name"], text=True
        ).strip()
        subprocess.run(
            [
                prefix + "ld",
                *map(str, objects),
                "--os3k",
                "--gc-sections",
                "--emit-relocs",
                "-static",
                "-T",
                str(ROOT / "os3k/os3k.lds"),
                "--start-group",
                str(ROOT / "os3k/build/libos3k.a"),
                libgcc,
                "--end-group",
                "-o",
                str(folder / "FileManager.elf"),
            ],
            check=True,
        )
        subprocess.run(
            [
                prefix + "objcopy",
                "-O",
                "binary",
                str(folder / "FileManager.elf"),
                str(folder / "FileManager.OS3KApp"),
            ],
            check=True,
        )
    return build


def Run(out, model, case, build, mame, timing=False):
    run = out / (model + "-" + case)
    c, path, before = fixture.Prepare(
        run, model, "baseline", build, out / model / "FileManager.OS3KApp"
    )
    flash = bytearray(before)
    j = c["journal"] - 0x400000
    s = c["scratch"] - 0x400000
    t = c["target"] - 0x400000
    capsule = (build / model / "capsule.bin").read_bytes()
    (run / "capsule.bin").write_bytes(capsule)
    flash[s : s + c["length"]] = flash[t : t + c["length"]]
    flash[j + 256 : j + 256 + len(capsule)] = capsule
    path.write_bytes(flash)
    before = bytes(flash)
    probe = run / "probe.lua"
    text = probe.read_text()
    text = (
        "local nativeCase="
        + json.dumps(case)
        + "\nlocal operation="
        + str(CASES[case])
        + "\nlocal nativeLaunched=false\n"
        + text
    )
    text += (HERE / "Probe.lua").read_text()
    if timing:
        text += (HERE / "Timing.lua").read_text()
    probe.write_text(text)
    cmd = fixture.Command(run, c, mame)
    with (run / "mame.log").open("w") as log:
        proc = subprocess.run(
            cmd,
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=120,
        )
    assert proc.returncode == 0 and not (run / "failure").exists(), (run / "mame.log").read_text()[
        -2500:
    ]
    if case.startswith("cut-") or case == "stuck-busy-return":
        assert (run / "cut").exists(), "cut point not reached"
        if case == "stuck-busy-return":
            assert (run / "native-unsafe").exists(), "unsafe return not observed"
        cut = path.read_bytes()
        assert cut[j + 40 : j + 48] == bytes.fromhex("434f4d54ffffffff")
        # Restore through SmallROM before the scanner; no CPU/SRAM state survives.
        for ram in (run / "nvram" / c["driver"]).iterdir():
            if ram != path:
                ram.unlink()
        lua = (
            "local out="
            + json.dumps(str(run))
            + "\nlocal neo="
            + str(model == "neo").lower()
            + '\nlocal recovery=true\nlocal updater=false\nlocal manual=false\nlocal cutMode=""\nlocal usbCase=false\nlocal flashEnd='
            + str(0x400000 + c["size"])
            + "\nlocal lcdModule="
            + json.dumps(str(ROOT / "tests/mame/asneo/NeoLCD.lua"))
            + "\n"
        )
        lua += "".join(
            f"local {k}={c[k]}\n"
            for k in [
                "stub",
                "hook",
                "target",
                "nextApplet",
                "length",
                "journal",
                "directory",
                "initMarker",
                "idle",
            ]
        )
        probe.write_text(lua + (BOOT / "Probe.lua").read_text())
        with (run / "resume.log").open("w") as log:
            proc = subprocess.run(
                cmd,
                cwd=run,
                env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
                stdout=log,
                stderr=subprocess.STDOUT,
                timeout=120,
            )
        assert proc.returncode == 0 and (run / "passed").exists(), (run / "resume.log").read_text()[
            -2500:
        ]
    else:
        assert (run / "native-passed").exists(), (run / "mame.log").read_text()[-2500:]
    after = path.read_bytes()
    expected = bytearray(before)
    if CASES[case] in (1, 7, 8, 9, 10, 11, 15, 16, 18):
        header = struct.pack(
            ">9I",
            0x46524A31,
            1 if model == "as3000" else 2,
            c["target"],
            c["length"],
            c["scratch"],
            zlib.crc32(before[s : s + c["length"]]),
            0x20000,
            len(capsule),
            zlib.crc32(capsule),
        )
        expected[j : j + 48] = header + struct.pack(">3I", zlib.crc32(header), 0x434F4D54, 0)
    assert after == expected, "collateral NOR changes or incomplete restoration"
    print(
        "PASS",
        model,
        case,
        (run / "native-passed").read_text().strip()
        if (run / "native-passed").exists()
        else "SmallROM recovered native interruption",
        flush=True,
    )
    if timing:
        print("TIMING", model, case, (run / "timing").read_text().strip(), flush=True)


def Main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--model", choices=fixture.MODELS)
    p.add_argument("--case", choices=CASES)
    p.add_argument("--output", type=Path)
    p.add_argument("--mame", type=Path, default=fixture.WS / "mame/mame")
    p.add_argument("--jobs", type=int, choices=(1, 2), default=1)
    a = p.parse_args()
    with (
        tempfile.TemporaryDirectory(prefix="fm-native-")
        if not a.output
        else __import__("contextlib").nullcontext(str(a.output.resolve())) as temp
    ):
        out = Path(temp)
        out.mkdir(exist_ok=True, parents=True)
        build = Build(out)

        def Model(model):
            for case in [a.case] if a.case else CASES:
                if (
                    case in ("bad-cfi", "geometry-boundary")
                    and model != "neo"
                    or case == "program-status"
                    and model != "as3000"
                ):
                    continue
                Run(out, model, case, build, a.mame.resolve())

        with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
            results = [
                pool.submit(Model, model) for model in ([a.model] if a.model else fixture.MODELS)
            ]
            for result in results:
                result.result()


if __name__ == "__main__":
    Main()
