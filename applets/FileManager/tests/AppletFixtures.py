"""Independently authored native applets for admission/streaming tests."""

import struct

CONTRACT = bytes.fromhex("464d49315ec371a927d4620b8fb53a90")


def Image(ident=0xB123, size=4096, ram=1024, compatible=False):
    assert size >= 154 and not size & 1
    image = bytearray((i * 29 + (i >> 8) * 3) & 255 for i in range(size))
    image[:148] = bytes(148)
    struct.pack_into(">5IHBB", image, 0, 0xC0FFEEAD, size, ram, 0, 0xFF000040, ident, 1, 0)
    image[24:60] = b"Install fixture".ljust(36, b"\0")
    struct.pack_into(">4I", image, 132, 148, 0, 1, 2)
    image[148:156] = bytes.fromhex("206f000c42904e75")
    if compatible:
        image[256:272] = CONTRACT
    image[-4:] = bytes.fromhex("cafefeed")
    return bytes(image)
