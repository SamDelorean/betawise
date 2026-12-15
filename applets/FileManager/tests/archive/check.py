#!/usr/bin/env python3
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
runpy.run_path(str(HERE / "check-record.py"))
runpy.run_path(str(HERE / "check-receipt.py"))
runpy.run_path(str(HERE / "check-unpack.py"))
runpy.run_path(str(HERE / "check-codec.py"))
runpy.run_path(str(HERE / "check-stack.py"))
with tempfile.TemporaryDirectory(prefix="fm-store-") as temporary:
    out = Path(temporary)
    (out / "Stub.c").write_text(
        '#include "FlashEngine.h"\nint32_t FlashEngineHostRun(FlashCommand* c){(void)c;return -3;}\n'
    )
    exe = out / "store"
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-DARCHIVE_STORE_HOST",
            "-DAPPLET_WALK_HOST",
            "-DFLASH_ENGINE_HOST",
            "-I" + str(APP),
            *[
                str(APP / x)
                for x in [
                    "ArchiveCodec.c",
                    "ArchiveRecord.c",
                    "ArchiveStore.c",
                    "AppletWalk.c",
                    "FlashEngine.c",
                ]
            ],
            str(HERE / "check-store.c"),
            str(out / "Stub.c"),
            "-o",
            str(exe),
        ],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
