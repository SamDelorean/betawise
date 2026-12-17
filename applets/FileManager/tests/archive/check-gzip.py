#!/usr/bin/env python3
"""Boot disposable editor-owner fixtures containing desktop gzip objects."""

import gzip
from pathlib import Path
import sys
import tempfile
import run

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from ArchiveFixtures import GzipRecord

with tempfile.TemporaryDirectory(prefix="fm-gzip-") as tmp:
    root = Path(tmp)
    for model in ("as3000", "neo"):
        image = bytearray(run.Build(root, platform=model))
        image[20:22] = bytes.fromhex("ff60")
        folder = root / model
        c, nor, before = run.Prepare(folder, model, image)
        offset = c["target"] - 0x400000 + len(image)
        valid = gzip.compress("Café\r".encode(), mtime=0) + gzip.compress(
            b"\nEnd", mtime=0
        )
        bad = bytearray(valid)
        bad[-8] ^= 1
        for i, data in enumerate((bad, gzip.compress(b"\xff"), valid)):
            record = GzipRecord(i + 1, "Book.txt.gz", data)
            before[offset : offset + len(record)] = record
            offset += len(record)
        nor.write_bytes(before)
        run.Execute(folder, c, image, request=0xEF)
        assert nor.read_bytes() == before
        print(
            "PASS",
            model,
            "gzip CRC, invalid UTF-8 cleanup, editor restore, collision and unchanged NOR",
        )
