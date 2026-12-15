"""Big-endian fixtures for the private recovery wire ABI."""

import struct
import zlib

HEADER_WORDS = 54
STEP_WORDS = 7


def CRC(plan):
    offset, parts = struct.unpack_from(">II", plan, 38 * 4)
    data = bytearray()
    size = struct.unpack_from(">I", plan, 12)[0]
    for i in range(size):
        if 16 <= i < 32 or 208 <= i < 212:
            continue
        if offset <= i < parts and (i - offset) % 28 >= 20:
            continue
        data.append(plan[i])
    return zlib.crc32(data)


def Seal(plan):
    struct.pack_into(">I", plan, 208, CRC(plan))
    struct.pack_into(">I", plan, 16, zlib.crc32(plan[:16] + plan[32:172]))


def Make(model, capsule, steps, generation=1, catalog=()):
    neo = model == "neo"
    base = 0x400000
    capacity = 0x400000 if neo else 0x100000
    bank0, bank1, scratch, unit = (
        (0x7D0000, 0x7E0000, 0x7F0000, 0x10000) if neo else (0x460000, 0x480000, 0x4A0000, 0x20000)
    )
    address = bank0 + 0x88
    regions = (
        [0, 8, 0x2000, 0x10000, 63, 0x10000, 0, 0, 0, 0, 0, 0]
        if neo
        else [0, 1, 0x4000, 0x4000, 2, 0x2000, 0x8000, 1, 0x18000, 0x20000, 7, 0x20000]
    )
    parts = []
    images = []
    for target, length, fragments in steps:
        first = len(parts)
        image = bytearray(b"\xff" * length)
        for source, offset, data in fragments:
            image[offset : offset + len(data)] = data
            parts.append((source, offset, len(data)))
        images.append((target, bytes(image), first, len(parts) - first))
    partOffset = HEADER_WORDS * 4 + len(images) * 28
    size = partOffset + len(parts) * 12
    catalogOffset = size
    size += len(catalog) * 16
    capOffset = (size + 1) & ~1
    words = [
        0x46524A32,
        0,
        generation,
        size,
        0,
        0x434F4D54,
        0xFFFFFFFF,
        0xFFFFFFFF,
        base,
        capacity,
        0x470000 if neo else 0x408000,
        base + capacity if neo else 0x4C0000,
        0x80000 if neo else 0x40000,
        2 if neo else 1,
        2 if neo else 1,
        255,
        0xAAA if neo else 0,
        0x554 if neo else 0,
        2 if neo else 4,
        *regions,
        scratch,
        scratch + unit,
        bank0,
        bank1,
        unit,
        len(images),
        len(parts),
        HEADER_WORDS * 4,
        partOffset,
        capOffset,
        len(capsule),
        zlib.crc32(capsule),
        0xF102,
        0xF100,
        catalogOffset,
        len(catalog),
        0xE0A if neo else 0xD82,
        0x35F8 if neo else 0x3568,
        0x3DFA if neo else 0x3D6A,
        0x35F6 if neo else 0x3566,
        0x35E6 if neo else 0x3556,
        0,
        0,
    ]
    assert len(words) == HEADER_WORDS
    image = bytearray(struct.pack(">" + str(len(words)) + "I", *words))
    for target, data, first, count in images:
        image += struct.pack(
            ">7I", target, len(data), zlib.crc32(data), first, count, 0xFFFFFFFF, 0xFFFFFFFF
        )
    for part in parts:
        image += struct.pack(">3I", *part)
    for entry in catalog:
        image += struct.pack(">4I", *entry)
    image += b"\xff" * (capOffset - len(image)) + capsule
    Seal(image)
    return address, image, images
