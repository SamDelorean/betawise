"""Proposed raw-file envelope, deliberately private to the MAME experiment."""

import struct
import zlib

PAYLOAD = 0xA0
STATE = 0x45
LIVE = 0xFF
DELETED = 0xFE


def Encode(name, payload, owner, fileId, tag):
    encoded = name.encode("utf-8")
    if not 0 < len(encoded) <= 72 or b"\0" in encoded:
        raise ValueError("prototype filenames require 1..72 UTF-8 bytes")
    size = (PAYLOAD + len(payload) + 5) & ~1
    image = bytearray(b"\xff" * size)
    struct.pack_into(">5IHBB", image, 0, 0xC0FFEEAD, size, 0, 0, 0xFE000000, 0xF100, 1, 0)
    image[0x18:0x3C] = encoded[:36].ljust(36, b"\0")
    image[0x3C:0x40] = bytes([1, 0, ord("a"), 1])
    # Native info[60]: 24 bytes metadata and 36 more filename bytes.
    struct.pack_into(
        ">4sBBBBHHIII",
        image,
        0x40,
        b"ARF1",
        1,
        LIVE,
        tag,
        len(encoded),
        owner,
        fileId,
        len(payload),
        len(payload),
        zlib.crc32(payload),
    )
    image[0x58:0x7C] = encoded[36:].ljust(36, b"\0")
    struct.pack_into(">6I", image, 0x7C, 0, 0, 0x94, 0, 1, 2)
    image[0x94:0x9C] = bytes.fromhex("206f000c42904e75")
    image[PAYLOAD : PAYLOAD + len(payload)] = payload
    image[-4:] = bytes.fromhex("cafefeed")
    return image


def Decode(image):
    marker, version, state, tag, length, owner, fileId, stored, logical, crc = struct.unpack_from(
        ">4sBBBBHHIII", image, 0x40
    )
    if marker != b"ARF1" or version != 1 or state not in (LIVE, DELETED):
        raise ValueError("unknown envelope")
    if not 0 < length <= 72 or stored != logical or PAYLOAD + stored > len(image) - 4:
        raise ValueError("invalid raw payload extent")
    name = (image[0x18:0x3C] + image[0x58:0x7C])[:length].decode("utf-8")
    payload = bytes(image[PAYLOAD : PAYLOAD + stored])
    if zlib.crc32(payload) != crc:
        raise ValueError("payload checksum")
    return dict(
        name=name, payload=payload, owner=owner, fileId=fileId, tag=tag, deleted=state == DELETED
    )


def Check():
    for name in ["script.py", "a" * 36 + "β" * 18]:
        for data in [b"", b"abc", bytes(range(256))]:
            image = Encode(name, data, 0x1234, 9, 0xAB)
            assert Decode(image) == dict(
                name=name, payload=data, owner=0x1234, fileId=9, tag=0xAB, deleted=False
            )
            old = bytes(image)
            image[STATE] &= DELETED
            assert Decode(image)["deleted"]
            assert [i for i, pair in enumerate(zip(old, image)) if pair[0] != pair[1]] == [STATE]
            if data:
                image[PAYLOAD] ^= 1
                try:
                    Decode(image)
                except ValueError:
                    pass
                else:
                    raise AssertionError("corrupt payload accepted")
