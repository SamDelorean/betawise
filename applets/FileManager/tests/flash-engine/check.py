#!/usr/bin/env python3
"""Firmware-free CUI contract tests; native acceptance is run.py."""

from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
with tempfile.TemporaryDirectory(prefix="fm-flash-model-") as temporary:
    exe = Path(temporary) / "model"
    for hardware in (1, 2):
        subprocess.run(
            [
                "cc",
                "-std=c99",
                "-O2",
                "-fPIE",
                "-pie",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-DFLASH_ENGINE_TEST",
                f"-DFM_HARDWARE={hardware}",
                "-I" + str(APP),
                str(HERE / "Model.c"),
                str(APP / "FlashEngineWorker.c"),
                "-o",
                str(exe),
            ],
            check=True,
        )
        subprocess.run([str(exe)], check=True, timeout=15)
        result = subprocess.run([str(exe), "stuck"], timeout=15)
        assert result.returncode == 73, "busy worker returned instead of staying in RAM"
        print("PASS stuck-busy stays in worker")
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-DFLASH_ENGINE_HOST",
            "-I" + str(APP),
            str(HERE / "Geometry.c"),
            str(APP / "FlashEngine.c"),
            "-o",
            str(exe),
        ],
        check=True,
    )
    subprocess.run([str(exe)], check=True, timeout=15)
