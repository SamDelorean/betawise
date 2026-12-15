#!/usr/bin/env python3
"""Bounded read-only tail-reference/update-map audit, not a non-use proof."""

import hashlib
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WS = ROOT.parent
inventory = json.loads((ROOT / "research/abi-audit/rom-inventory.json").read_text())
small_inventory = {
    r["name"]: r
    for r in json.loads(
        (ROOT / "research/flash-b3/shared-library-init/updater-stream.json").read_text()
    )["smallroms"]
}
CASES = {
    "as3000": (
        0x403A96,
        0x404000,
        {
            "main": {
                0x2822: "AND.W stack displacement followed by MOVE.W opcode",
                0x17E2C: "MOVEA.L stack displacement followed by MOVE.W opcode",
                0x18AF2: "MOVEA.L stack displacement followed by MOVE.W opcode",
            },
            "small": {},
        },
    ),
    "neo_3_15": (
        0x40581A,
        0x406000,
        {
            "main": {
                0x3E559: "resource/numeric data, unaligned raw match",
                0x3F0C9: "unaligned overlap with IEEE double 100.0",
                0x3F9F7: "unaligned overlap with IEEE double 100.0",
                0x403CA: "LEA stack displacement followed by ADDQ.L opcode",
            },
            "small": {0x400C: "LEA stack displacement followed by ADDQ.L opcode"},
        },
    ),
}
for name, (begin, end, classifications) in CASES.items():
    r = next(r for r in inventory if r["name"] == name)
    main = (WS / r["path"]).read_bytes()
    assert hashlib.sha256(main).hexdigest() == r["sha256"]
    s = small_inventory[name]
    small = (WS / s["path"]).read_bytes()
    assert hashlib.sha256(small).hexdigest() == s["sha256"]
    assert len(small) + 0x400000 == begin
    for kind, data in [("main", main), ("small", small)]:
        # Every byte offset, including odd offsets, to avoid missing literals.
        hits = {
            i: int.from_bytes(data[i : i + 4], "big")
            for i in range(len(data) - 3)
            if begin <= int.from_bytes(data[i : i + 4], "big") < end
        }
        assert set(hits) == set(classifications[kind]), (name, kind, hits)
        print(name, kind, "SHA256", hashlib.sha256(data).hexdigest())
        for off, address in hits.items():
            print(f"  raw +{off:06X} -> {address:06X}: {classifications[kind][off]}")
    if name == "as3000":
        assert main[0x2820:0x2828] == bytes.fromhex("c06f00403f40000c")
        for off in [0x17E2A, 0x18AF0]:
            assert main[off : off + 10] == bytes.fromhex("286f00403f6c0020000a")
    else:
        # This witness establishes a numeric-data match, not a pointer.
        assert struct.unpack_from(">d", main, 0x3F0CA)[0] == 100.0
        assert struct.unpack_from(">d", main, 0x3F9F8)[0] == 100.0
        assert main[0x403C8:0x403CE] == small[0x400A:0x4010] == bytes.fromhex("4fef00405c8f")
    segments = []
    for off in range(0x50, 0x70, 8):
        address, length = struct.unpack_from(">II", main, off)
        if address == length == 0:
            break
        rounded = (length + 1023) & ~1023
        assert address + rounded <= begin or address >= end, "update segment overlaps measured tail"
        segments.append(f"{address:06X}..{address + rounded:06X}")
    print("  Main-system update descriptor ranges:", ", ".join(segments), "(exclusive ends)")
    print("  PASS no declared update segment or genuine reviewed literal targets measured tail")
print("LIMIT: descriptor ranges are not physical erase extents. Computed accesses,")
print("integrity checks and SmallROM self-replacement are not excluded by this audit.")
