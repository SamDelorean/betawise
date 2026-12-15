#!/usr/bin/env python3
"""Build raw emulator-only bootstrap/capsule blobs, never installable applets."""

from pathlib import Path
import subprocess
import argparse

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def Build(out):
    out.mkdir(parents=True, exist_ok=True)
    cc = "m68k-linux-gnu-gcc"
    ld = "m68k-linux-gnu-ld"
    objcopy = "m68k-linux-gnu-objcopy"
    for model, begin, limit, hook in [
        ("as3000", 0x403A96, 0x403F98, 0x403F98),
        ("neo", 0x40581A, 0x405F98, 0x405F98),
    ]:
        folder = out / model
        folder.mkdir(exist_ok=True)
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
            "-Wall",
            "-Wextra",
            "-Werror",
        ]
        if model == "neo":
            flags += ["-DNEO"]
        for name in ["Bootstrap.S", "Bootstrap.c", "Recovery.c"]:
            subprocess.run(
                [cc, *flags, "-c", str(HERE / name), "-o", str(folder / (name + ".o"))], check=True
            )
        for name, address, entry, objects in [
            ("bootstrap", begin, "BootstrapEntry", ["Bootstrap.S.o", "Bootstrap.c.o"]),
            ("capsule", 0x20000, "RecoveryEntry", ["Recovery.c.o"]),
        ]:
            script = folder / (name + ".ld")
            script.write_text(
                f"SECTIONS {{ .text {address} : SUBALIGN(2) {{ *(.entry) *(.text*) *(.rodata*) }} /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }} }}"
            )
            subprocess.run(
                [
                    ld,
                    "-e",
                    entry,
                    "-T",
                    str(script),
                    *[str(folder / o) for o in objects],
                    "-o",
                    str(folder / (name + ".elf")),
                ],
                check=True,
            )
            subprocess.run(
                [
                    objcopy,
                    "-O",
                    "binary",
                    str(folder / (name + ".elf")),
                    str(folder / (name + ".bin")),
                ],
                check=True,
            )
            symbols = subprocess.check_output(
                ["m68k-linux-gnu-nm", str(folder / (name + ".elf"))], text=True
            )
            assert any(
                line.split() == [f"{address:08x}", "T", entry] for line in symbols.splitlines()
            ), symbols
            blob = (folder / (name + ".bin")).read_bytes()
            if len(blob) & 1:
                blob += b"\xff"
                (folder / (name + ".bin")).write_bytes(blob)
            assert len(blob) <= (limit - begin if name == "bootstrap" else 8192)
            print(model, name, len(blob), "bytes", flush=True)
        (folder / "trampoline.bin").write_bytes(bytes.fromhex("4ef9") + begin.to_bytes(4, "big"))
    return out


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    a = p.parse_args()
    Build(a.output.resolve())
