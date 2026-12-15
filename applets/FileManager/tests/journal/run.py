#!/usr/bin/env python3
"""Fill the durable append log and qualify its native bank checkpoint."""

from pathlib import Path
import struct
import importlib.util
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
spec = importlib.util.spec_from_file_location("compaction_run", APP / "tests/compaction/run.py")
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)
with tempfile.TemporaryDirectory(prefix="fm-journal-") as temporary:
    root = Path(temporary)
    image = run.archive.Build(root)
    for model in ["as3000", "neo"]:
        folder = root / model
        c, nor, before = run.archive.Prepare(folder, model, image)
        run.Execute(folder, c, True, journal=True)
        after = nor.read_bytes()
        unit = 0x10000 if model == "neo" else 0x20000
        bank0 = 0x7D0000 if model == "neo" else 0x460000
        bank1 = bank0 + unit
        # First 256 intents stay intact; only bank one is erased/published.
        for i in range(256):
            a = bank0 + unit - 8192 + i * 32 - 0x400000
            assert struct.unpack_from(">7I", after, a) == (
                0x46525031,
                0,
                c["target"] + len(image),
                140,
                0x12340000 + i,
                i,
                0xF100A1F1,
            )
        a = bank1 + unit - 8192 - 0x400000
        assert struct.unpack_from(">7I", after, a) == (
            0x46525031,
            1,
            c["target"] + len(image),
            140,
            0x12340100,
            256,
            0xF100A1F1,
        )
        assert after[a + 32 : bank1 + unit - 0x400000] == b"\xff" * (8192 - 32)
        expected = bytearray(before)
        start = 0x405A96 if model == "neo" else 0x403A96
        smallEnd = 0x406000 if model == "neo" else 0x404000
        for first, end in [(start, smallEnd), (c["patch"], c["patch"] + 4), (bank0, bank1 + unit)]:
            expected[first - 0x400000 : end - 0x400000] = after[first - 0x400000 : end - 0x400000]
        assert after == expected, "checkpoint changed pool, scratch, System or unrelated NOR"
        print(
            "PASS", model, "256 intents, checkpoint rollover, next epoch and whole NOR", flush=True
        )
