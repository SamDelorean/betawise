#!/usr/bin/env python3
"""Excessive live/deleted fragmentation must fail before publication."""

from pathlib import Path
import importlib.util
import struct
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
spec = importlib.util.spec_from_file_location("compaction_run", APP / "tests/compaction/run.py")
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)


def Record(serial, deleted):
    h = bytearray(b"\xff" * 136)
    struct.pack_into(">5IHBB", h, 0, 0xC0FFEEAD, 140, 0, 0, 0xFE000000, 0xF100, 0, 0)
    h[24:32] = b"FMA0\0\0\4" + bytes([127 if deleted else 255])
    struct.pack_into(">HBB", h, 32, 0xA1F1, 0, 0)
    struct.pack_into(">13I", h, 36, 0, 0, 0, 0, serial, 0, 0, 0, 0, 0, 0, 0, 0)
    h[80:88] = b"\0" * 8
    struct.pack_into(">I", h, 88, 0)
    h[92:108] = b"Empty".ljust(16, b"\0")
    struct.pack_into(">HH", h, 108, 1, 255)
    struct.pack_into(">I", h, 132, 136)
    struct.pack_into(">I", h, 48, zlib.crc32(h[:31] + h[32:48] + h[52:]))
    return h + bytes.fromhex("cafefeed")


with tempfile.TemporaryDirectory(prefix="fm-compaction-limit-") as temporary:
    root = Path(temporary)
    for model in ["as3000", "neo"]:
        image = run.archive.Build(root, platform=model)
        folder = root / model
        c, nor, before = run.archive.Prepare(folder, model, image)
        run.Execute(folder, c, True)
        staged = bytearray(nor.read_bytes())
        a = c["target"] - 0x400000
        while struct.unpack_from(">I", staged, a)[0] == 0xC0FFEEAD:
            a += struct.unpack_from(">I", staged, a + 4)[0]
        for i in range(1100):
            staged[a : a + 140] = Record(100 + i, i % 2 == 0)
            a += 140
        nor.write_bytes(staged)
        run.Execute(folder, c, True, limit=True)
        assert nor.read_bytes() == staged, "refused compaction mutated NOR"
        print(
            "PASS",
            model,
            "1100 alternating archive records: span limit refused before writes",
            flush=True,
        )
