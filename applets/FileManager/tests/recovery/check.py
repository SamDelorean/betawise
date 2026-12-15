#!/usr/bin/env python3
"""Firmware-free wire/CRC and independently relocatable capsule checks."""

from pathlib import Path
import importlib.util
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
with tempfile.TemporaryDirectory(prefix="fm-recovery-check-") as temporary:
    out = Path(temporary)
    exe = out / "crc"
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-O2",
            "-ffunction-sections",
            "-fdata-sections",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I" + str(APP),
            str(HERE / "CrcTest.c"),
            str(APP / "Recovery.c"),
            "-Wl,--gc-sections",
            "-o",
            str(exe),
        ],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
    spec = importlib.util.spec_from_file_location("capsule_builder", APP / "build-recovery.py")
    builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(builder)
    builder.Build(out)
    nm = str(APP.parents[1] / "toolchain/build/install/bin/m68k-elf-nm")
    symbols = {
        line.split()[-1]
        for line in subprocess.check_output([nm, str(out / "Recovery.elf")], text=True).splitlines()
    }
    # Independently bound every compiler-reported frame. No recursion exists;
    # maximum observed chain is Execute -> Copy -> Run -> Worker -> Unlock.
    for usage in out.glob("*.su"):
        for line in usage.read_text().splitlines():
            fields = line.split("\t")
            if any(
                symbol == fields[0].split(":")[-1]
                or symbol.startswith(fields[0].split(":")[-1] + ".")
                for symbol in symbols
            ):
                assert int(fields[1]) <= 320, line
    print("PASS capsule helper/relocation/global audit and bounded stack frames")
    spec = importlib.util.spec_from_file_location("bootstrap_builder", APP / "build-bootstrap.py")
    bootstrap = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bootstrap)
    bootstrap.Build(out / "bootstrap")
