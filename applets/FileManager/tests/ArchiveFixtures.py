"""Independent native archive envelopes for USB/recovery acceptance."""

import struct
import zlib


def Record(serial, name, data=b"", *, codec=0, layout=1, password=b"", deleted=False):
    stored = data
    if codec == 1:
        assert data and len(set(data)) == 1
        counts = [0] * 16
        counts[1] = 1
        stored = struct.pack(">16H", *counts) + data[:1] + bytes((len(data) + 7) // 8)
    prefix = min(len(stored), 20) if layout else 0
    size = (136 + len(stored) - prefix + 5) & ~1
    h = bytearray(b"\xff" * 136)
    struct.pack_into(">5IHBB", h, 0, 0xC0FFEEAD, size, 0, 0, 0xFE000000, 0xF100, 0, 0)
    h[24:32] = b"FMA0" + bytes([0, codec, layout, 127 if deleted else 255])
    struct.pack_into(">HBB", h, 32, 0xA1F1, 0, 0)
    struct.pack_into(
        ">13I",
        h,
        36,
        len(data),
        len(stored),
        zlib.crc32(data),
        0,
        serial,
        zlib.crc32(stored),
        len(data),
        len(data),
        len(data),
        0,
        0,
        0,
        0,
    )
    h[80:88] = password.ljust(7, b"\0") + b"\0"
    struct.pack_into(">I", h, 88, 0)
    assert len(name.encode()) <= 15
    h[92:108] = name.encode().ljust(16, b"\0")
    struct.pack_into(">HH", h, 108, 1, 255)
    h[112:132] = stored[:prefix].ljust(20, b"\xff")
    struct.pack_into(">I", h, 132, 136)
    struct.pack_into(">I", h, 48, zlib.crc32(h[:31] + h[32:48] + h[52:]))
    return (
        bytes(h)
        + stored[prefix:]
        + b"\xff" * (size - 140 - len(stored) + prefix)
        + bytes.fromhex("cafefeed")
    )


def Records(base):
    nested = Record(99, "Nested")
    raw = Record(1, "Raw.txt", b"x" * 32 + nested + b"\x00\x80\xff raw archive\n" * 37)
    compressed = Record(2, "Compressed.md", b"A" * 8193, codec=1, layout=0)
    protected = Record(3, "Protected", b"secret", password=b"pass")
    deleted = Record(4, "Deleted", b"old", deleted=True)
    damaged = bytearray(Record(5, "Bad metadata", b"bad"))
    damaged[48] ^= 1
    records = [raw, compressed, protected, deleted, bytes(damaged)]
    addresses = []
    cursor = base
    for record in records:
        addresses.append(cursor)
        cursor += len(record)
    return records, addresses, base + 136 + 32 - 20


async def Check(Op, records, addresses, nested, writable):
    ids = (await Op(0x1004))[0][0]
    assert struct.unpack("<3I", ids) == (2, 0x10001, 0x20001)
    info = (await Op(0x1005, [0x20001]))[0][0]
    assert struct.unpack_from("<HHHQQI", info) == (1, 2, 1, len(records[0]) + len(records[1]), 0, 0)
    wanted = [a | 0x80000000 for a in addresses[:2]]
    for parent in [0, 0xFFFFFFFF]:
        data = (await Op(0x1007, [0x20001, 0, parent]))[0][0]
        assert struct.unpack("<3I", data) == (2, *wanted)
    for i, h in enumerate(wanted):
        metadata = (await Op(0x1008, [h]))[0][0]
        assert struct.unpack_from("<IHHI", metadata) == (0x20001, 0x3000, 1, len(records[i]))
        assert (await Op(0x1009, [h]))[0][0] == records[i]
        await Op(0x100B, [h], want=0x200F if writable else 0x2005)
    for a in addresses[2:] + [nested, 0x400000]:
        await Op(0x1008, [a | 0x80000000], want=0x2009)
        await Op(0x1009, [a | 0x80000000], want=0x2009)
    await Op(0x1007, [0x20001, 0, 0x10001], want=0x201A)
    print(
        "PASS native archive USB: both codecs/layouts, exact envelopes, readonly and hidden/forged handles",
        flush=True,
    )
