"""Execute the production family loader with independent records under QEMU."""

from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[4]
SOURCE = ROOT / "research/flash-b3/downward-family.S"
COMPILER = ROOT / "toolchain/build/install/bin/m68k-elf-gcc"
WORKER_BYTES = 7168
STRIDE = 128
RECORD_BYTES = 80
DRIVER = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern int grid(const unsigned char*, unsigned char*, const void**);
uint32_t InstalledBounds[3];
static unsigned char output[16 + 7168 + 16], expected[7168];

int main(void) {
    uint32_t header[5];
    unsigned trial = 0;
    long pageSize = sysconf(_SC_PAGESIZE);
    if(pageSize <= 0) {
        return 1;
    }
    size_t page = (size_t)pageSize;
    while(fread(header, sizeof header, 1, stdin) == 1) {
        unsigned span = header[0], length = header[3];
        size_t mapped = (span + page - 1) / page * page;
        unsigned char* allocation = mmap(0, mapped + page, PROT_READ | PROT_WRITE,
                                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if(allocation == MAP_FAILED || !span || length > sizeof expected) {
            return 2;
        }
        unsigned char* flash = allocation + mapped - span;
        if(fread(InstalledBounds, sizeof InstalledBounds, 1, stdin) != 1 ||
           fread(flash, span, 1, stdin) != 1 ||
           (length && fread(expected, length, 1, stdin) != 1)) {
            return 3;
        }
        /* Invalid bindings must be refused before any flash read. Valid
         * windows end immediately before the inaccessible guard page. */
        if(mprotect(allocation + (header[4] ? 0 : mapped),
                    header[4] ? mapped + page : page, PROT_NONE)) {
            return 4;
        }
        memset(output, 0xa6, sizeof output);
        const void* record = NULL;
        int status = grid(flash, output + 16, &record);
        if(status != (int32_t)header[1] ||
           (status == 1 && (record != flash + header[2] ||
                            memcmp(output + 16, expected, length)))) {
            fprintf(stderr, "loader case %u status %d expected %d\n",
                    trial, status, (int32_t)header[1]);
            return 5;
        }
        for(unsigned i = 0; i < 16; ++i) {
            if(output[i] != 0xa6 || output[16 + 7168 + i] != 0xa6) {
                fprintf(stderr, "loader case %u overwrote a RAM canary\n", trial);
                return 6;
            }
        }
        /* Successful short workers must leave the unused output untouched. */
        if(status == 1) {
            for(unsigned i = length; i < 7168; ++i) {
                if(output[16 + i] != 0xa6) {
                    return 7;
                }
            }
        }
        if(munmap(allocation, mapped + page)) {
            return 8;
        }
        ++trial;
    }
    return ferror(stdin) ? 9 : 0;
}
'''


def Seal(record, commit):
    struct.pack_into(">IH", record, 74, zlib.crc32(record[:74]), commit)
    return record


def Record(parts, sites, commit):
    record = bytearray(RECORD_BYTES)
    record[:4] = b"Dwn4"
    for index, (sources, content, length) in enumerate(parts):
        struct.pack_into(">4IH", record, 20 + 18 * index,
                         *sources, zlib.crc32(content), length)
    struct.pack_into(">4I", record, 56, *sites)
    return Seal(record, commit)


def Cases(commit, limit):
    cases = []

    def Add(name, image, status, expected=b"", selected=0, bounds=None, protected=False):
        binding = bounds if bounds is not None else (0x408000, 0x408000 + len(image))
        encoded = struct.pack(">II", *binding)
        encoded += struct.pack(">I", zlib.crc32(encoded))
        header = struct.pack(">5I", len(image), status & 0xffffffff,
                             selected, len(expected), protected)
        cases.append((name, header + encoded + image + expected))

    def Image(lengths=(2, 0), span=8192, retries=0, offset=0, sites=None):
        image = bytearray(b"\xff" * span)
        parts = []
        expected = b""
        source = STRIDE
        for index, length in enumerate(lengths):
            content = bytes((i * 37 + 13 + index) & 255 for i in range(length))
            image[source:source + length] = content
            parts.append(((source,) * 3, content, length))
            expected += content
            source += length
        # Point failed retries at a known incorrect, still in-bounds copy.
        sources, content, length = parts[0]
        parts[0] = ((span - length,) * retries + sources[retries:], content, length)
        record = Record(parts, sites if sites is not None else (offset,) * 4, commit)
        image[offset:offset + RECORD_BYTES] = record
        return image, record, expected

    Add("empty", bytes(8192), 0)
    for first, second in [(2, 0), (126, 0), (128, 0), (7168, 0),
                          (2, 7166), (7166, 2), (3584, 3584)]:
        image, record, expected = Image((first, second))
        Add(f"parts-{first}-{second}", image, 1, expected)
    for first in range(2, WORKER_BYTES, STRIDE):
        image, record, expected = Image((first, WORKER_BYTES - first))
        Add(f"capacity-split-{first}", image, 1, expected)
    image, record, expected = Image((0, 2))
    Add("empty-first-nonempty-second", image, -1)
    image, record, expected = Image((2, 2))
    struct.pack_into(">3I", record, 38, 8190, 8190, 130)
    image[:RECORD_BYTES] = Seal(record, commit)
    Add("second-part-third-source", image, 1, expected)
    struct.pack_into(">3I", record, 38, 8190, 8190, 8190)
    image[:RECORD_BYTES] = Seal(record, commit)
    Add("second-part-all-sources-corrupt", image, -1)
    for retry in (1, 2):
        image, record, expected = Image(retries=retry)
        Add(f"source-retry-{retry}", image, 1, expected)
    image, record, expected = Image(retries=3)
    Add("all-sources-corrupt", image, -1)

    for index in range(4):
        sites = [1, 2, 3, 4]
        sites[index] = 0
        image, record, expected = Image(sites=sites)
        Add(f"site-{index}", image, 1, expected)
    image, record, expected = Image(sites=(1, 2, 3, 4))
    Add("unlisted-site", image, 0)

    image, record, expected = Image(offset=8192 - STRIDE)
    Add("last-record", image, 1, expected, 8192 - STRIDE)
    for source in (8190, 129):
        image, record, expected = Image()
        content = b"OK"
        image[source:source + 2] = content
        record = Record([((source,) * 3, content, 2), ((0,) * 3, b"", 0)], (0,) * 4, commit)
        image[:RECORD_BYTES] = record
        Add(f"source-{source}", image, 1, content)

    image, record, expected = Image()
    # Identical records are legal at multiple advertised locations.
    struct.pack_into(">4I", record, 56, 0, 256, 512, 768)
    Seal(record, commit)
    image[:RECORD_BYTES] = record
    image[256:256 + RECORD_BYTES] = record
    Add("identical-records", image, 1, expected, 256)
    # Vary each body word, including the last one, to exercise DBNE exit.
    for offset in range(0, 74, 2):
        if offset in (0, 2):
            continue  # The tag is independently required before comparison.
        conflict = bytearray(record)
        conflict[offset + 1] ^= 1
        # Preserve each candidate's membership in its site list.
        if offset in (56, 58, 60, 62):
            continue
        Seal(conflict, commit)
        image[256:256 + RECORD_BYTES] = conflict
        Add(f"conflict-{offset}", image, -1)

    for field, values in [(36, (0, 1, 7169, 7170, 65534, 65535)),
                          (54, (1, 7168, 65534, 65535))]:
        for value in values:
            image, record, expected = Image()
            struct.pack_into(">H", record, field, value)
            image[:RECORD_BYTES] = Seal(record, commit)
            Add(f"length-{field}-{value}", image, -1)
    for source in (8191, 8192, 0xfffffffe, 0xffffffff):
        image, record, expected = Image()
        struct.pack_into(">I", record, 20, source)
        image[:RECORD_BYTES] = Seal(record, commit)
        Add(f"bad-source-{source}", image, -1)
    for corruption in (0, 74, 78, 79):
        image, record, expected = Image()
        image[corruption] ^= 1
        Add(f"unpublished-or-corrupt-{corruption}", image, 0)

    # Minimum valid span; source ends exactly at its guarded boundary.
    image = bytearray(128)
    image[-2:] = b"OK"
    record = Record([((126,) * 3, b"OK", 2), ((0,) * 3, b"", 0)], (0,) * 4, commit)
    image[:RECORD_BYTES] = record
    Add("tiny-exact-end", image, 1, b"OK")
    struct.pack_into(">H", record, 36, 130)
    image[:RECORD_BYTES] = Seal(record, commit)
    Add("tiny-span-underflow", image, -1)
    for begin, end in [(0x408000, 0x408000), (0x408080, 0x408000),
                       (0x400000, 0x408000), (0x408000, limit + 128),
                       (0x408002, 0x408100), (0x408000, 0x4080fe),
                       (0xffffff80, 0x408000)]:
        Add(f"bounds-{begin:x}-{end:x}", bytes(128), -1,
            bounds=(begin, end), protected=True)
    return cases


def Main():
    with tempfile.TemporaryDirectory(prefix="dwn4-loader-") as temporary:
        folder = Path(temporary)
        (folder / "Driver.c").write_text(DRIVER)
        for family, commit, limit in [("AS", 255, 0x500000), ("NEO", 0, 0x800000)]:
            subprocess.run([
                COMPILER, "-m68000", "-mno-os3k-relax", "-mno-sep-data",
                "-DDWN4_AUTO", "-DHOST_TEST", "-D" + family, "-c", SOURCE,
                "-o", folder / "Loader.o",
            ], check=True)
            subprocess.run([
                "m68k-linux-gnu-gcc", "-static", "-Wall", "-Wextra", "-Werror",
                "-Wl,-z,noexecstack", folder / "Driver.c", folder / "Loader.o",
                "-o", folder / "loader",
            ], check=True)
            cases = Cases(commit, limit)
            result = subprocess.run(
                ["qemu-m68k", folder / "loader"],
                input=b"".join(payload for name, payload in cases),
                capture_output=True, timeout=60,
            )
            assert result.returncode == 0, (family, [name for name, payload in cases],
                                             result.stderr.decode())
            print("PASS", family, len(cases), "assembly loader cases", flush=True)


if __name__ == "__main__":
    Main()
