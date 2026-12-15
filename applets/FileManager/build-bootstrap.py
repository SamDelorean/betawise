#!/usr/bin/env python3
"""Build/audit a ROM-independent immutable SmallROM bootstrap template."""

from pathlib import Path
import argparse
import json
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def Build(out):
    out.mkdir(parents=True, exist_ok=True)
    prefix = str(ROOT / "toolchain/build/install/bin/m68k-elf-")
    flags = [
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
        "-fomit-frame-pointer",
        "-ffunction-sections",
        "-fdata-sections",
        "-fno-asynchronous-unwind-tables",
        "-Wall",
        "-Wextra",
        "-Werror",
    ]
    objects = []
    for name, source in [
        ("Entry", "RecoveryBootstrap.S"),
        ("Boot", "RecoveryBootstrap.c"),
        ("CRC", "Recovery.c"),
    ]:
        obj = out / (name + ".o")
        objects.append(str(obj))
        subprocess.run(
            [prefix + "gcc", *flags, "-c", str(HERE / source), "-o", str(obj)], check=True
        )
    subprocess.run([prefix + "objcopy", "--remove-section=.entry", objects[-1]], check=True)
    script = out / "Bootstrap.lds"
    script.write_text(
        "SECTIONS { .text 0 : { *(.entry) *(.text*) *(.rodata*) *(.bootstrap.config) } BootstrapBodyEnd = .; .table 0x508 : { *(.recovery.crc.table) } .data : { *(.data*) } .bss : { *(.bss*) *(COMMON) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
    )
    elf = out / "Bootstrap.elf"
    binary = out / "Bootstrap.bin"
    subprocess.run(
        [
            prefix + "ld",
            "--gc-sections",
            "--emit-relocs",
            "-e",
            "RecoveryBootstrapEntry",
            "-T",
            str(script),
            *objects,
            "-o",
            str(elf),
        ],
        check=True,
    )
    assert not subprocess.check_output([prefix + "nm", "-u", str(elf)], text=True)
    reloc = subprocess.check_output([prefix + "objdump", "-r", str(elf)], text=True)
    assert all(t not in reloc for t in ["R_68K_32", "R_68K_16 ", "R_68K_GOT"]), reloc
    symbols = subprocess.check_output([prefix + "nm", "-S", str(elf)], text=True)
    assert not any(
        line.split()[-2] in ("B", "b", "D", "d")
        for line in symbols.splitlines()
        if len(line.split()) >= 3
    ), symbols
    offsets = {
        line.split()[-1]: int(line.split()[0], 16)
        for line in symbols.splitlines()
        if len(line.split()) >= 3
    }
    assert offsets["RecoveryBootstrapEntry"] == 0
    subprocess.run(
        [prefix + "objcopy", "--gap-fill=0xff", "-O", "binary", str(elf), str(binary)], check=True
    )
    assert offsets["BootstrapBodyEnd"] <= 0x502, offsets["BootstrapBodyEnd"]
    assert binary.stat().st_size <= 0x56A and not binary.stat().st_size & 1
    assert binary.read_bytes()[0x502:0x508] == b"\xff" * 6
    (out / "Offsets.json").write_text(json.dumps(offsets))
    (out / "BootstrapBlob.h").write_text(
        "#ifndef FILE_MANAGER_BOOTSTRAP_BLOB_H\n#define FILE_MANAGER_BOOTSTRAP_BLOB_H\n"
        + "static const unsigned char BootstrapBlob[] = {"
        + ",".join("0x%02x" % b for b in binary.read_bytes())
        + "};\n"
        + "enum {BootstrapConfigOffset = %d};\n#endif\n" % offsets["RecoveryBootstrapConfiguration"]
    )
    print(
        "Immutable bootstrap:",
        binary.stat().st_size,
        "bytes; PC-relative, no ROM-version table",
        flush=True,
    )
    return binary, offsets


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    Build(parser.parse_args().output.resolve())
