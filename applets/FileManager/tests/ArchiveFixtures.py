"""Independent native archive envelopes for USB/recovery acceptance."""

import gzip
import struct
import zlib


def Record(serial, name, data=b"", *, codec=0, password=b"", deleted=False):
    stored = data
    if codec == 1:
        enc = zlib.compressobj(wbits=-10)
        stored = enc.compress(data) + enc.flush()
    size = (136 + len(stored) + 5) & ~1
    h = bytearray(b"\xff" * 136)
    struct.pack_into(">5IHBB", h, 0, 0xC0FFEEAD, size, 0, 0, 0xFE000000, 0xF100, 0, 0)
    h[24:32] = b"FMA0" + bytes([0, codec, 4, 127 if deleted else 255])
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
    struct.pack_into(">I", h, 132, 136)
    struct.pack_into(">I", h, 48, zlib.crc32(h[:31] + h[32:48] + h[52:]))
    return (
        bytes(h)
        + stored
        + b"\xff" * (size - 140 - len(stored))
        + bytes.fromhex("cafefeed")
    )


def Records(base):
    nested = Record(99, "Nested")
    raw = Record(1, "Raw.txt", b"x" * 32 + nested + b"\x00\x80\xff raw archive\n" * 37)
    compressed = Record(2, "Compressed.md", b"A" * 8193, codec=1)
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
    return records, addresses, base + 136 + 32


async def Check(Op, records, addresses, nested, writable, event=None):
    ids = (await Op(0x1004))[0][0]
    assert struct.unpack("<3I", ids) == (2, 0x10001, 0x20001)
    info = (await Op(0x1005, [0x20001]))[0][0]
    fields = struct.unpack_from("<HHHQQI", info)
    if writable:
        assert (
            fields[:3] == (3, 2, 0)
            and fields[3] > fields[4] > 0
            and fields[5] == 0xFFFFFFFF
        ), fields
    else:
        assert fields == (1, 2, 1, len(records[0]) + len(records[1]), 0, 0), fields
    wanted = [a | 0x80000000 for a in addresses[:2]]
    for parent in [0, 0xFFFFFFFF]:
        data = (await Op(0x1007, [0x20001, 0, parent]))[0][0]
        assert struct.unpack("<3I", data) == (2, *wanted)
    for i, h in enumerate(wanted):
        metadata = (await Op(0x1008, [h]))[0][0]
        assert struct.unpack_from("<IHHI", metadata) == (
            0x20001,
            0x3000,
            1,
            len(records[i]),
        )
        assert (await Op(0x1009, [h]))[0][0] == records[i]
        await Op(0x100B, [h], want=0x200F if writable else 0x2005)
    for a in addresses[2:] + [nested, 0x400000]:
        await Op(0x1008, [a | 0x80000000], want=0x2009)
        await Op(0x1009, [a | 0x80000000], want=0x2009)
    await Op(0x1007, [0x20001, 0, 0x10001], want=0x201A)
    print(
        "PASS native archive USB: both codecs, exact envelopes, readonly and hidden/forged handles",
        flush=True,
    )

    if not writable:
        return b""
    data = gzip.compress(b"chapters\n" * 90000, mtime=0)
    name = "Book.txt.gz"
    metadata = bytearray(52)
    struct.pack_into("<IHHI", metadata, 0, 0x20001, 0x3000, 0, len(data))
    metadata += bytes([len(name) + 1]) + name.encode("utf-16le") + bytes(5)
    response = (await Op(0x100C, [0x20001, 0], metadata))[1]
    handle = struct.unpack("<3I", response)[2]
    assert handle == (addresses[-1] + len(records[-1])) | 0x80000000
    await Op(0x100D, payload=data)
    if event:
        await event(0x4002, handle)
    assert (await Op(0x1009, [handle]))[0][0] == data
    await Op(0x100B, [handle])
    if event:
        await event(0x4003, handle)
    await Op(0x1009, [handle], want=0x2009)
    # Independently construct the expected tombstoned NOR image.
    print("PASS gzip USB append, exact readback and tombstone", flush=True)
    return GzipRecord(5, name, data, deleted=True)


def GzipRecord(serial, name, data, deleted=False):
    image = bytearray(Record(serial, name, data, codec=2, deleted=deleted))
    image[32:34] = bytes(2)
    image[60:132] = bytes(72)
    image[92 : 92 + len(name)] = name.encode()
    struct.pack_into(
        ">I", image, 48, zlib.crc32(image[:31] + image[32:48] + image[52:136])
    )
    return image
