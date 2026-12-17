#!/usr/bin/env python3
"""Build/audit a private relocatable RAM blob with the pinned OS3K compiler."""

from pathlib import Path
import argparse
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def Build(out, prefix=None, *, hardware):
    out.mkdir(parents=True, exist_ok=True)
    prefix = prefix or str(ROOT / "toolchain/build/install/bin/m68k-elf-")
    flags = [
        f"-DFM_HARDWARE={hardware}",
        "-m68000",
        "-mno-os3k-relax",
        "-mno-sep-data",
        "-mpcrel",
        "-Os",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-jump-tables",
        "-fno-pic",
        "-fno-pie",
        "-fno-stack-protector",
        "-fomit-frame-pointer",
        "-fno-asynchronous-unwind-tables",
        "-Wall",
        "-Wextra",
        "-Werror",
    ]
    obj = out / "FlashRam.o"
    elf = out / "FlashRam.elf"
    binary = out / "FlashRam.bin"
    subprocess.run(
        [prefix + "gcc", *flags, "-c", str(HERE / "FlashEngineWorker.c"), "-o", str(obj)],
        check=True,
    )
    (out / "FlashRam.lds").write_text(
        "SECTIONS { .text 0 : { *(.entry) *(.text*) *(.rodata*) } .data : { *(.data*) } .bss : { *(.bss*) *(COMMON) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
    )
    subprocess.run(
        [
            prefix + "ld",
            "--emit-relocs",
            "-e",
            "FlashWorker",
            "-T",
            str(out / "FlashRam.lds"),
            str(obj),
            "-o",
            str(elf),
        ],
        check=True,
    )
    undefined = subprocess.check_output([prefix + "nm", "-u", str(elf)], text=True)
    assert not undefined, undefined
    reloc = subprocess.check_output([prefix + "objdump", "-r", str(elf)], text=True)
    assert "R_68K_32" not in reloc and "R_68K_16 " not in reloc and "R_68K_GOT" not in reloc, reloc
    symbols = subprocess.check_output([prefix + "nm", "-S", str(elf)], text=True)
    assert not any(
        line.split()[-2] in ("B", "b", "D", "d")
        for line in symbols.splitlines()
        if len(line.split()) >= 3
    ), symbols
    subprocess.run([prefix + "objcopy", "-O", "binary", str(elf), str(binary)], check=True)
    blob = binary.read_bytes()
    assert 0 < len(blob) <= 2048 and not len(blob) & 1
    assert any(
        line.split()[0] == "00000000" and line.split()[-1] == "FlashWorker"
        for line in symbols.splitlines()
    ), symbols
    header = (
        "/* Generated audited RAM worker; no persistent applet RAM. */\nstatic const unsigned char FlashBlob[] = {"
        + ",".join(str(b) for b in blob)
        + "};\n"
    )
    path = out / "FlashBlob.h"
    if not path.exists() or path.read_text() != header:
        path.write_text(header)
    return binary


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    p.add_argument("--hardware", type=int, choices=(1, 2), required=True)
    a = p.parse_args()
    Build(a.output.resolve(), hardware=a.hardware)
