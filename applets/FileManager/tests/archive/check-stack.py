#!/usr/bin/env python3
"""Pinned 68000 codec stack budgets and absence of retained codec workspace."""

from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
prefix = str(ROOT / "toolchain/build/install/bin/m68k-elf-")
with tempfile.TemporaryDirectory(prefix="fm-codec-stack-") as temporary:
    out = Path(temporary)
    frames = {}
    for name in ["ArchiveCodec", "ArchiveStore", "ArchiveFiles"]:
        obj = out / (name + ".o")
        subprocess.run(
            [
                prefix + "gcc",
                "-Os",
                "-fstack-usage",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-I" + str(ROOT / "os3k"),
                "-I" + str(ROOT / "os3k/build"),
                "-I" + str(APP),
                "-c",
                str(APP / (name + ".c")),
                "-o",
                str(obj),
            ],
            check=True,
        )
        for line in obj.with_suffix(".su").read_text().splitlines():
            function, bytes_, kind = line.split("\t")
            assert kind in ["static", "dynamic,bounded"], line
            function = function.split(":")[-1].split(".")[0]
            frames[function] = int(bytes_)
        if name == "ArchiveCodec":
            symbols = subprocess.check_output([prefix + "nm", str(obj)], text=True).splitlines()
            assert not any(
                len(x.split()) >= 3 and x.split()[-2] in ["b", "B", "d", "D", "C"] for x in symbols
            ), symbols
            assert not any(
                x.split()[-1] in ["malloc", "calloc", "realloc", "alloca"] for x in symbols
            ), symbols
    for name, maximum in [
        ("BuildHuffmanCodes", 3300),
        ("ArchiveCodecPrepare", 96),
        ("ArchiveCodecEmit", 128),
        ("ArchiveDecodeBegin", 384),
        ("ArchiveDecodeRead", 96),
        ("ArchiveStoreBackup", 1600),
        ("ArchiveFileRestore", 1400),
    ]:
        assert frames[name] <= maximum, (name, frames[name], maximum)
    # BuildHuffmanCodes is noinline and returns before Emit can call a flash sink. The
    # 3.2 KiB tree is absent while the private 2 KiB RAM worker is live.
    print("PASS codec transient-stack budgets; no writable globals or heap calls", frames)
