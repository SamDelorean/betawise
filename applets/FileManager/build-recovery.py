#!/usr/bin/env python3
"""Build the private, independently executable recovery capsule."""

from pathlib import Path
import argparse
import importlib.util
import subprocess
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def Build(out):
    out.mkdir(parents=True, exist_ok=True)
    prefix = str(ROOT / "toolchain/build/install/bin/m68k-elf-")
    spec = importlib.util.spec_from_file_location(
        "flash_worker_builder", HERE / "build-flash-worker.py"
    )
    builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(builder)
    builder.Build(out)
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
        "-fno-stack-protector",
        "-fomit-frame-pointer",
        "-ffunction-sections",
        "-fdata-sections",
        "-fstack-usage",
        "-fno-asynchronous-unwind-tables",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-flto",
        "-I" + str(out),
    ]
    objects = []
    for name in ["Recovery", "RecoveryDisplay", "FlashEngine", "FlashEngineWorker"]:
        obj = out / (name + ".o")
        objects.append(str(obj))
        subprocess.run(
            [
                prefix + "gcc",
                *flags,
                *(["-DFLASH_RECOVERY_ONLY"] if name == "FlashEngineWorker" else []),
                "-c",
                str(HERE / (name + ".c")),
                "-o",
                str(obj),
            ],
            check=True,
        )
    script = out / "Recovery.lds"
    script.write_text(
        "SECTIONS { .text 0 : { *(.entry) *(.text*) *(.rodata*) *(.recovery.crc.table) } .data : { *(.data*) } .bss : { *(.bss*) *(COMMON) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
    )
    elf = out / "Recovery.elf"
    binary = out / "Recovery.bin"
    subprocess.run(
        [
            prefix + "gcc",
            *flags,
            "-nostdlib",
            "-Wl,--gc-sections,--emit-relocs,-e,RecoveryExecute,-T," + str(script),
            *objects,
            "-o",
            str(elf),
        ],
        check=True,
    )
    assert not subprocess.check_output([prefix + "nm", "-u", str(elf)], text=True)
    reloc = subprocess.check_output([prefix + "objdump", "-r", str(elf)], text=True)
    assert all(token not in reloc for token in ["R_68K_32", "R_68K_16 ", "R_68K_GOT"]), reloc
    symbols = subprocess.check_output([prefix + "nm", "-S", str(elf)], text=True)
    assert not any(
        line.split()[-2] in ("B", "b", "D", "d")
        for line in symbols.splitlines()
        if len(line.split()) >= 3
    ), symbols
    assert any(
        line.split()[0] == "00000000" and line.split()[-1] == "RecoveryExecute"
        for line in symbols.splitlines()
    ), symbols
    subprocess.run([prefix + "objcopy", "-O", "binary", str(elf), str(binary)], check=True)
    # The immutable loader reserves 8 KiB: keep 1 KiB capsule stack and
    # 128 bytes above the loader stack marker. It rechecks actual SP at runtime.
    size = binary.stat().st_size
    assert size <= 8192 - 1024 - 128 and not size & 1
    (out / "RecoveryBlob.h").write_text(
        "#ifndef FILE_MANAGER_RECOVERY_BLOB_H\n#define FILE_MANAGER_RECOVERY_BLOB_H\nstatic const unsigned char RecoveryBlob[] = {"
        + ",".join("0x%02x" % b for b in binary.read_bytes())
        + "};\n#define RECOVERY_BLOB_CRC 0x%08xu\n#endif\n" % zlib.crc32(binary.read_bytes())
    )
    print("Recovery capsule:", size, "bytes; no external code or writable globals", flush=True)
    return binary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    Build(parser.parse_args().output.resolve())
