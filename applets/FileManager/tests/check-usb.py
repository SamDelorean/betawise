#!/usr/bin/env python3
"""Deterministic packet tests of the applet responder against synthetic RAM.

No USB device, firmware image, network, emulator session or screen is used.
"""
import ctypes
import os
from pathlib import Path
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parent


def Container(kind, code, tid, body=b''):
    return struct.pack('<IHHI', 12 + len(body), kind, code, tid) + body


def ObjectInfo(name, size):
    data = bytearray(52)
    struct.pack_into('<IHHI', data, 0, 0x10001, 0x3000, 0, size)
    return bytes(data) + bytes([len(name) + 1]) + name.encode('utf-16le') + b'\0\0\0\0\0'


class Peer:
    def __init__(self, lib):
        self.lib = lib
        self.tid = 0

    def Send(self, data):
        size = self.lib.UsbPacketSize()
        for off in range(0, len(data), size):
            part = data[off:off+size]
            assert self.lib.MtpCanReceive()
            self.lib.MtpReceive(part, len(part))

    def Drain(self):
        packets = []
        size = self.lib.UsbPacketSize()
        buf = ctypes.create_string_buffer(size)
        for _ in range(10000):
            if not self.lib.MtpHasOutput():
                break
            n = self.lib.MtpTransmit(buf)
            assert 0 <= n <= size
            packets.append(buf.raw[:n])
        else:
            raise AssertionError('output did not finish')
        containers, offset = [], 0
        while offset < len(packets):
            data = b''
            while len(data) < 4 or len(data) < struct.unpack_from('<I', data)[0]:
                assert offset < len(packets) and packets[offset]
                data += packets[offset]
                offset += 1
            assert len(data) == struct.unpack_from('<I', data)[0]
            if len(data) % size == 0:
                assert packets[offset] == b''
                offset += 1
            containers.append(struct.unpack_from('<IHHI', data)[1:] + (data[12:],))
        return containers

    def Op(self, code, params=(), payload=None, want=0x2001):
        self.tid += 1
        self.Send(Container(1, code, self.tid, struct.pack('<'+'I'*len(params), *params)))
        if payload is not None:
            self.Send(Container(2, code, self.tid, payload))
        result = self.Drain()
        assert result[-1][:3] == (3, want, self.tid), (hex(code), result)
        return result


with tempfile.TemporaryDirectory(prefix='file-manager-usb-') as tmp:
    library = Path(tmp) / 'usb.so'
    subprocess.run(
        [
            "cc",
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-shared",
            "-fPIC",
            "-DASFS_HOST",
            "-DAPPLET_WALK_HOST",
            "-I" + str(HERE / "stubs"),
            str(APP / "ArchiveUsb.c"),
            str(APP / "ArchiveRecord.c"),
            str(APP / "ArchiveCodec.c"),
            str(APP / "AppletWalk.c"),
            str(APP / "Mtp.c"),
            str(APP / "UsbFiles.c"),
            str(APP / "UsbText.c"),
            str(APP / "UsbUpload.c"),
            str(HERE / "UsbFixture.c"),
            "-o",
            str(library),
        ],
        check=True,
    )
    lib = ctypes.CDLL(str(library))
    packetSize = int(os.environ.get('FILE_MANAGER_PACKET_SIZE', '8'))
    assert packetSize in (8, 64)
    lib.FixturePacketSize(packetSize)
    lib.MtpReceive.argtypes = [ctypes.c_char_p, ctypes.c_uint8]
    lib.FixtureNamed.argtypes = [ctypes.c_char_p]
    lib.FixtureEncoded.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    for ptp in (0, 1):
        for writable in (0, 1):
            lib.MtpReset()
            lib.FixtureInit(ptp, writable)
            assert lib.MtpInit() == 0
            peer = Peer(lib)
            device = peer.Op(0x1001)[0][3]
            assert struct.unpack_from('<I', device, 2)[0] == (0 if ptp else 6)
            peer.Op(0x1002, [1])
            handles = peer.Op(0x1007, [0xffffffff, 0, 0])[0][3]
            # System + Fixture folders; FIRST + SPECIAL files; no SECRET.
            assert struct.unpack_from('<I', handles)[0] == 4
            assert peer.Op(0x1009, [1])[0][3] == b'123456789'
            peer.Op(0x1005, [0x10001])
            if not writable:
                for code in (0x100b, 0x100c, 0x100d):
                    peer.Op(code, [1], want=0x2005)
            else:
                peer.Op(0x100b, [2], want=0x200f)  # Special native record.
                lib.FixtureRejectFolder()
                before = lib.FixtureCount()
                peer.Op(0x100c, [0x10001, 0x10002], ObjectInfo('WRONG.BIN', 1),
                        want=0x201a)
                assert lib.FixtureCount() == before
                for name in ('.HIDDEN', ' LEADING', 'TRAILING ', 'BR[ACK]'):
                    peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo(name, 1), want=0xa806)
                made = []
                for size in (0, 1, 7, 8, 9, 127, 128, 129, 511, 512, 513, 4096):
                    payload = bytes((i*73+19) & 255 for i in range(size))
                    response = peer.Op(0x100c, [0x10001, 0x10001],
                                       ObjectInfo(f'T{size}.BIN', size))[-1][3]
                    handle = struct.unpack('<III', response)[2]
                    peer.Op(0x100d, payload=payload)
                    assert peer.Op(0x1009, [handle])[0][3] == payload
                    made.append((handle, payload))
                peer.Op(0x100b, [made[1][0]])
                for handle, payload in made[2:]:
                    assert peer.Op(0x1009, [handle])[0][3] == payload
                peer.Op(0x1008, [made[1][0]], want=0x2009)
                peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('SPECIAL.BIN', 1),
                        want=0x200f)
                before = lib.FixtureCount()
                peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('CANCEL.BIN', 4096))
                peer.tid += 1
                peer.Send(Container(1, 0x100d, peer.tid))
                peer.Send(struct.pack('<IHHI', 4108, 2, 0x100d, peer.tid) + b'x'*128)
                lib.MtpReset()
                assert lib.FixtureCount() == before + 1
                peer.Op(0x1002, [2])
                assert peer.Op(0x1009, [1])[0][3] == b'123456789'
            # Lose all volatile protocol state halfway through a download.
            # Native files survive; a new session must rebuild its handles.
            peer.tid += 1
            peer.Send(Container(1, 0x1009, peer.tid, struct.pack('<I', 1)))
            out = ctypes.create_string_buffer(packetSize)
            assert lib.MtpTransmit(out) > 0
            lib.MtpForget()
            assert lib.MtpInit() == 0
            peer.Op(0x1007, [0xffffffff, 0, 0], want=0x2003)
            peer.Op(0x1002, [3])
            assert peer.Op(0x1009, [1])[0][3] == b'123456789'
            peer.Op(0x1003)
            print(f'PASS {"PTP" if ptp else "MTP"} {"read/write" if writable else "read only"}')

    def Metadata(peer, handle):
        body = peer.Op(0x1008, [handle])[0][3]
        chars = body[52]
        name = body[53:53+2*(chars-1)].decode('utf-16le')
        return name, struct.unpack_from('<I', body, 8)[0], struct.unpack_from('<H', body, 6)[0]

    for owner in (0xA000, 0xFF60):
        lib.MtpReset()
        lib.FixtureInit(0, 1)
        lib.FixtureOwner(owner, 1)
        encoded = (b'## Heading\r\nA\xb1\x04\xb1bold\xb2\x04\xb2 '
                   b'\xb1\x01\xb1HIDDEN\xb2\x01\xb2'
                   b'\xbf\x08UNDO\x08\xbf'
                   b'\xb0\xb0\xb0 caf\xe9 \x93quote\x94\x8fEND\xa7')
        lib.FixtureEncoded(encoded, len(encoded))
        assert lib.MtpInit() == 0
        peer = Peer(lib)
        peer.Op(0x1002, [1])
        expected = '## Heading\nAbold ° café “quote”END'.encode()
        assert Metadata(peer, 1)[:2] == ('FIRST.BIN.md', len(expected))
        assert peer.Op(0x1009, [1])[0][3] == expected
        assert Metadata(peer, 2) == ('FIRST.BIN.raw', len(encoded), 1)
        assert peer.Op(0x1009, [2])[0][3] == encoded
        peer.Op(0x100b, [2], want=0x200f)
        peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('BAD.raw', 1), want=0x200f)
        for index, (source, suffix) in enumerate([
                ('', '.txt'), ('plain\r\ntext\rnext\n', '.txt'), ('# Heading\n', '.md'),
                ('## Heading\n', '.md'), ('### Heading\n', '.md'),
                ('**bold**', '.md'), ('***bold italic***', '.md'),
                ('__bold__', '.md'), ('___bold italic___', '.md'),
                ('under_score', '.txt'), ('```code```', '.md'), ('- item', '.md'),
                ('a'*63+'**split**', '.md'), ('a'*127+'é€°', '.txt'),
                ('a'*127+'\r\nnext', '.txt'), ('“quoted” € café °', '.txt')]):
            wire = b'\xef\xbb\xbf'+source.encode()
            canonical = source.replace('\r\n', '\n').replace('\r', '\n').encode()
            response = peer.Op(0x100c, [0x10001, 0x10001],
                               ObjectInfo(f'Doc{index}.txt', len(wire)))[-1][3]
            handle = struct.unpack('<III', response)[2]
            peer.Op(0x100d, payload=wire)
            assert Metadata(peer, handle)[:2] == (f'Doc{index}'+suffix, len(canonical))
            assert peer.Op(0x1009, [handle])[0][3] == canonical
            assert Metadata(peer, handle+1)[0] == f'Doc{index}.raw'
            # Read-only mirror never grants a deletion path to the source.
            peer.Op(0x100b, [handle+1], want=0x200f)
        peer.Op(0x100b, [handle])
        peer.Op(0x1008, [handle], want=0x2009)
        peer.Op(0x1008, [handle+1], want=0x2009)
        # Text suffix and case changes address the same native basename.
        # Replacement must invalidate old handles without creating a duplicate.
        first = peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('Literal.txt', 3))[-1][3]
        old = struct.unpack('<III', first)[2]
        peer.Op(0x100d, payload=b'old')
        count = lib.FixtureCount()
        second = peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('literal.md', 3))[-1][3]
        new = struct.unpack('<III', second)[2]
        peer.Op(0x100d, payload=b'new')
        assert lib.FixtureCount() == count
        peer.Op(0x1008, [old], want=0x2009)
        assert peer.Op(0x1009, [new])[0][3] == b'new'
        response = peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('EMPTY.md', 0))[-1][3]
        empty = struct.unpack('<III', response)[2]
        peer.Op(0x100d, payload=b'')
        assert Metadata(peer, empty) == ('EMPTY.txt', 0, 0)
        assert peer.Op(0x1009, [empty])[0][3] == b''
        for wire, want in [(b'\xc0\xaf', 0xa806), (b'\xe2\x82', 0xa806),
                           ('emoji 😀'.encode(), 0xa806), (b'bad\0text', 0xa806)]:
            before = lib.FixtureCount()
            existed = bool(lib.FixtureNamed(b'INVALID'))
            peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('INVALID.md', len(wire)))
            peer.Op(0x100d, payload=wire, want=want)
            assert lib.FixtureCount() == before + (not existed)
            file_id = lib.FixtureNamed(b'INVALID')
            assert file_id and lib.FileQuerySize(file_id) == 0
        for code in range(0xA1, 0xC0):
            if code == 0xB0:
                continue
            wire = chr(code).encode()
            peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('RESERVED.txt', len(wire)))
            peer.Op(0x100d, payload=wire, want=0xa806)
            file_id = lib.FixtureNamed(b'RESERVED')
            assert file_id and lib.FileQuerySize(file_id) == 0
        peer.Op(0x1003)
        # Advanced exports are disabled by default and selected on-device only.
        lib.FixtureInit(0, 1)
        lib.FixtureOwner(owner, 0)
        assert lib.MtpInit() == 0
        peer = Peer(lib)
        peer.Op(0x1002, [1])
        body = peer.Op(0x1007, [0xffffffff, 0, 0])[0][3]
        assert struct.unpack_from('<I', body)[0] == 4
        assert Metadata(peer, 1)[0].endswith('.txt')
        peer.Op(0x1003)
        for malformed in (b'bad\xbf\0text', b'bad\xb0x', b'bad\xb1\4X',
                          b'bad\xbf\10oops\7\xbf', b'\xa8<FORM>data\x9d'):
            lib.FixtureInit(0, 1)
            lib.FixtureOwner(owner, 1)
            lib.FixtureEncoded(malformed, len(malformed))
            assert lib.MtpInit() == 0
            peer = Peer(lib)
            peer.Op(0x1002, [1])
            assert Metadata(peer, 1)[0] == 'FIRST.BIN.raw'
            assert peer.Op(0x1009, [1])[0][3] == malformed
            peer.Op(0x1003)
        print(f'PASS owner {owner:04X}: text codecs, Markdown, UTF-8 and read-only raw aliases')

    # Direct replacement uses a single allocation; failure keeps an ordinary
    # empty file. No journal, staging name, or old-content preservation.
    lib.FixtureNamed.argtypes = [ctypes.c_char_p]
    lib.MtpForget()
    lib.FixtureInit(0, 1)
    assert lib.MtpInit() == 0
    peer = Peer(lib)
    peer.Op(0x1002, [1])
    assert lib.FileAccessTag(1, 0x2D, None) == 0
    response = peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('FIRST.BIN', 4096))[-1][3]
    handle = struct.unpack('<III', response)[2]
    peer.tid += 1
    peer.Send(Container(1, 0x100d, peer.tid))
    peer.Send(struct.pack('<IHHI', 4108, 2, 0x100d, peer.tid)+b'x'*256)
    file_id = lib.FixtureNamed(b'FIRST.BIN')
    assert file_id and lib.FileQuerySize(file_id) == 0
    assert lib.FixtureCount() == 3
    lib.MtpForget()
    assert lib.MtpInit() == 0
    peer.Op(0x1002, [2])
    file_id = lib.FixtureNamed(b'FIRST.BIN')
    assert lib.FileQuerySize(file_id) == 0
    # No space for a second allocation: deleting the old reserved file must
    # reclaim enough RAM for the replacement before creation.
    lib.FixtureFreeBudget(0)
    peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('FIRST.BIN', 3))
    peer.Op(0x100d, payload=b'new')
    file_id = lib.FixtureNamed(b'FIRST.BIN')
    assert lib.FileQuerySize(file_id) == 3
    tag = ctypes.c_uint16()
    assert lib.FileAccessTag(file_id, 0, ctypes.byref(tag)) == 0 and tag.value == 0x2D
    assert lib.FileTestFlags(file_id, 4) == 0
    peer.Op(0x100c, [0x10001, 0x10001], ObjectInfo('SECRET.BIN', 1))
    peer.Op(0x100d, payload=b'x', want=0x200f)
    assert lib.FixtureNamed(b'SECRET.BIN')
    print('PASS direct replacement, delayed length, interrupted empty files and protected collisions')

    # Independent archived native envelopes; no RAM IDs or fixed handle array.
    from ArchiveFixtures import Records, Record

    lib.FixtureArchiveBytes.argtypes = [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]
    for ptp in [0, 1]:
        for writable in [0, 1]:
            lib.FixtureInit(ptp, writable)
            records, addresses, nested = Records(0x450000)
            for address, record in zip(addresses, records):
                lib.FixtureArchiveBytes(address, record, len(record))
            after_gap = addresses[-1] + len(records[-1]) + 1024
            ghost = Record(6, "Past gap")
            lib.FixtureArchiveBytes(after_gap, ghost, len(ghost))
            assert lib.MtpInit() == 0
            peer = Peer(lib)
            peer.Op(0x1002, [7])
            ids = peer.Op(0x1004)[0][3]
            assert struct.unpack("<3I", ids) == (2, 0x10001, 0x20001)
            info = peer.Op(0x1005, [0x20001])[0][3]
            assert struct.unpack_from("<HHHQQI", info) == (
                1,
                2,
                1,
                len(records[0]) + len(records[1]),
                0,
                0,
            )
            handles = peer.Op(0x1007, [0x20001, 0, 0])[0][3]
            wanted = [a | 0x80000000 for a in addresses[:2]]
            assert struct.unpack("<3I", handles) == (2, *wanted)
            assert struct.unpack("<I", peer.Op(0x1006, [0x20001, 0, 0])[0][3])[0] == 2
            assert struct.unpack("<I", peer.Op(0x1007, [0x20001, 0x3004, 0])[0][3])[0] == 0
            # Root-only and all-storage traversal retain distinct address handles.
            assert struct.unpack("<3I", peer.Op(0x1007, [0x20001, 0, 0xFFFFFFFF])[0][3]) == (
                2,
                *wanted,
            )
            all_handles = peer.Op(0x1007, [0xFFFFFFFF, 0, 0])[0][3]
            assert (
                struct.unpack_from("<I", all_handles)[0] == 6
                and list(struct.unpack("<6I", all_handles[4:]))[-2:] == wanted
            )
            for index, h in enumerate(wanted):
                metadata = peer.Op(0x1008, [h])[0][3]
                assert struct.unpack_from("<IHHI", metadata) == (
                    0x20001,
                    0x3000,
                    1,
                    len(records[index]),
                )
                n = metadata[52]
                name = metadata[53 : 53 + 2 * (n - 1)].decode("utf-16le")
                assert (
                    name == f"{index + 1:08X}-A1F1-" + ["Raw.txt", "Compressed.md"][index] + ".fma"
                )
                assert peer.Op(0x1009, [h])[0][3] == records[index]
                peer.Op(0x100B, [h], want=0x200F if writable else 0x2005)
            for a in addresses[2:] + [nested, after_gap, 0x400000, 0x450001]:
                peer.Op(0x1008, [a | 0x80000000], want=0x2009)
                peer.Op(0x1009, [a | 0x80000000], want=0x2009)
            peer.Op(
                0x100C,
                [0x20001, 0],
                ObjectInfo("No.fma", 4) if writable else None,
                want=0x200F if writable else 0x2005,
            )
            # Corrupt body metadata stays inspectable, but checksum failure must
            # precede any GetObject payload. Protected objects remain invisible.
            lib.FixtureArchiveBytes(addresses[0] + 136, b"!", 1)
            peer.Op(0x1009, [wanted[0]], want=0x2002)
            lib.MtpForget()
            lib.FixtureInit(ptp, writable)
            assert lib.MtpInit() == 0
            peer = Peer(lib)
            peer.Op(0x1002, [8])
            assert struct.unpack("<2I", peer.Op(0x1004)[0][3]) == (1, 0x10001)
            peer.Op(0x1009, [wanted[0]], want=0x2009)
    print(
        "PASS archive USB: both layouts/codecs, exact envelopes, readonly, private/deleted/damaged records, forged handles, filters and reset"
    )

    # Cursor-based enumeration is independent of the 256 mutable RAM handles.
    lib.FixtureInit(0, 1)
    base = 0x450000
    for i in range(1000):
        record = Record(100 + i, "Empty")
        lib.FixtureArchiveBytes(base + i * 140, record, len(record))
    assert lib.MtpInit() == 0
    peer = Peer(lib)
    peer.Op(0x1002, [9])
    data = peer.Op(0x1007, [0x20001, 0, 0])[0][3]
    assert struct.unpack_from("<I", data)[0] == 1000
    assert list(struct.unpack("<1000I", data[4:])) == [
        (base + i * 140) | 0x80000000 for i in range(1000)
    ]
    assert peer.Op(0x1007, [0x20001, 0, 0])[0][3] == data
    peer.Op(0x1007, [0x20001, 0, 0x10001], want=0x201A)
    print(
        "PASS 1000 archive handles: sequential cursor, repeated enumeration and storage-parent isolation"
    )
