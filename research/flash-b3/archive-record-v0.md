# Version-zero file archives

FileManager uses fixed `F100` native removed-app envelopes for file versions.
The ID identifies the kind, not the codec, release or individual file. Repeated
IDs are intentional: native enumeration skips these envelopes. Version, codec
and layout are explicit bytes. `F101`..`F103` remain reserved for future kinds.

All integers are big endian. The native header occupies 136 bytes (`0x88`),
followed by the complete stored payload and an even-aligned `CAFEFEED` footer.
Layout 4 is mandatory. Padding is FF. The callback offset at
`0x84` remains `0x88`; no executable callback is stored or called.

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 00 | 24 | Native magic, size, zero RAM/settings, FE removed flags, F100 ID, zero language |
| 18 | 4 | FMA0 format magic |
| 1C | 4 | Version 0, codec 0 raw, 1 DEFLATE or 2 gzip, layout 4 contiguous, live FF/deleted 7F |
| 20 | 4 | Owner ID, original native group, required flags (zero) |
| 24 | 12 | Decoded extent, stored extent, decoded CRC32 |
| 30 | 4 | Header CRC32 |
| 34 | 8 | Nonzero serial, stored CRC32 |
| 3C | 20 | Native current/saved lengths, historical capacity, reservation, position |
| 50 | 8 | Seven password bytes, opaque native byte |
| 58 | 20 | Native flags, sixteen name bytes |
| 6C | 4 | Original ID and tag (provenance) |
| 70 | 20 | Reserved, erased FF |
| 84 | 4 | Fixed callback offset 88 |
| 88 | variable | Contiguous stored bytes |

CRC32 uses the reflected IEEE polynomial. The header CRC excludes itself and
its monotonic deletion byte. Serial numbers distinguish versions and never wrap;
exhaustion refuses another append. Unknown required formats are rejected.

The raw extent is `max(length, saved_length)`, preserving meaningful editor gap,
formatting and retained undo bytes without copying unused allocator slack. The
52 semantic descriptor bytes exclude all backing/mirror pointers. Restoration
allocates a fresh native file and retains its ID, pointer and capacity; it then
copies and verifies the payload before publishing semantic lengths. AlphaWord
and BetaWriter new copies use an unbound tag; replacements retain the destination
slot tag and current-file flag. Historical capacity is not an allocation demand.
Missing owners and disabled user groups are rejected before replacement deletion.

### Desktop gzip objects

Codec 2 stores the original gzip file byte for byte. The owner and group
are zero. Both lengths and both checksums refer to the stored gzip bytes.
Offsets 3C through 5B are zero. Offsets 5C through 83 store a NUL-terminated
ASCII filename padded with zeros. This variant has no native descriptor.
The [USB transfer contract](archive-usb.md) covers import and restoration.

## Publication and interruption

Payload, header excluding its signature, and footer are programmed and verified
before the four-byte native signature is published last. Interrupted writes stop
the native scanner at the previous tail. They never remove the RAM original.
A later append cannot overwrite programmed orphan bytes, or land the next scanner
header on their embedded contents: four FF bytes remain before any nonblank tail.
Deletion only clears the independent live byte. Use **C** for
[compaction](compaction-publication.md) to reclaim the space.

Archive moves delete RAM only after verified publication. Unarchive deletes its
archive source only after verified restoration. Replacement removes the old RAM
file before allocation; interruption can therefore leave it missing or empty,
while the archive remains recoverable. There is no claim of atomic RAM replacement.
Passwords follow native device protection and are not encryption.

## Workspace and UI

Ordinary backups need no recovery installation. The first compaction or
USB applet installation requires [Dwn4 recovery](compaction-publication.md).
It uses one scratch sector and a descriptor inside File Manager. Trailing
vendor ROM data and smaller boot sectors can further reduce usable space.

No SmallROM programming occurs on focus. Setup displays the permanent recovery
change and interruption risk, the actual reserved size, and the incompatibility
with vendor erase/compaction. A/B archive-move/backup are distinct; V opens a
separate all-owner archive list with versions, restoration and deletion. Pages
hold at most 250 entries to respect the native picker byte index.

Qualification uses disposable emulator NOR/RAM only. Both native allocators pass
large saved/current-length round trips, password/opaque metadata, mirror isolation,
replacement tags, witness-file preservation and whole-NOR collateral checks. Cuts
at payload, metadata, footer, both signature words and deletion pass retained-RAM
reopening and lost-RAM native scanning. Firmware-free tests interrupt after every
programmed byte. Physical hardware installation remains unqualified.

The production dialogs also pass native-key setup cancellation (no NOR change),
backup, replacement cancellation, deletion cancellation and deletion on both
models. Neo compares complete screens with independently rendered nine-pixel
font references; test-only cursor calls preserve registers/scratch, verify
geometry and return/state, take three identical controller samples and restore
the original mode. The empty-list check caught and fixed a row-context lifetime
bug. A 300-version host fixture crosses the picker page boundary and verifies
serial ordering after deletion and reopen. Existing USB/browser acceptance
passes with the new shortcuts and space information.

## Contiguous layout and DEFLATE

The stored bytes start at 0x88. Total size is 140 plus the stored length,
rounded up to even alignment. The stored CRC covers exactly the payload.
Codec 1 is one raw RFC 1951 stream. The encoder uses dynamic Huffman codes
and a 1 KiB LZ77 window. A counting pass determines the size and checksum
before flash programming. Incompressible inputs and code lengths above
15 bits fall back to raw storage. Verification rejects out-of-window
matches, output length mismatches, trailing bytes and CRC failures.

The decoder reuses its code-length workspace for two 64-entry tables.
Long codes use canonical decoding. Native verification retains a 1 KiB
history ring and computes CRC incrementally. Restore takes history from
the unpublished destination. The stored payload remains in flash.

Run `python3 tests/archive/run.py --compressed --case complete` and
`python3 tests/archive/check-ui.py` from the FileManager directory.
The emulator fills unused stack below the active frame, measures from
RAM top, and checks for at least 768 bytes of margin. Tests cover the
native allocator, flash programming, verification, replacement, modal
dialogs and firmware callbacks. Canary measurements are observed peaks
at four-byte resolution. They cannot detect untouched stack allocations.

Measured peaks for a 131,072-byte repeated-byte source with a 65,539-byte
current length and a retained witness file, in bytes from RAM top.

| Operation | AS3000 | Neo |
| --- | ---: | ---: |
| Backup through the native test entry | 5,552 | 5,520 |
| Restore or replace through that entry | 3,044 | 3,044 |
| Gzip text restore via `tests/archive/check-gzip.py` | 2,156 | 2,156 |
| Backup through the production modal | 5,616 | 5,632 |
| Browse, replace and delete through the production modal | 3,392 | 4,692 |

The smallest observed margin was 4,608 bytes out of 10,240. UI tests enter
the production dialogs from the acceptance applet. The values include
its calling frame, firmware calls and the emulator's active interrupts.

## File Manager size audit

The following sizes count the complete OS3KApp in bytes. To reproduce the
compiler comparisons, start with 1324bc1 in a disposable copy. Append
`CFLAGS += -fno-inline-functions-called-once` or `CFLAGS += -fno-inline`
inside the platform branch after including Makefile.common. Rebuild both
targets with the pinned compiler. Keep the worker and SDK builds unchanged.
Compare `wc -c build/*/*.OS3KApp` in the applet directory. Use
`-fopt-info-inline-optimized` to inspect call sites and a linker map to
check which input sections survived garbage collection.

| Change from 1324bc1 | AS3000 | Neo |
| --- | ---: | ---: |
| Baseline at -Os | 78,862 | 80,998 |
| Omit Flash.o and FlashWorker.o | 78,862 | 80,998 |
| Disable inlining functions called once | 79,246 | 81,518 |
| Disable ordinary inlining | 80,324 | 83,160 |
| Inline volatile byte reads | 78,026 | 80,162 |
| Also remove unused USB counters | 78,036 | 80,144 |
| Also remove unused helpers and simplify record reads | 77,924 | 79,976 |

Only the applicable recovery gate and slot template survive in each image.
At 4f0f2bd the linker discarded the Intel probe driver, the AS3000 build's
Neo USB backend and both unused archive entry points. The shared record
reader still handled unpublished records. Removing that path and its
wrapper reduced the reader itself. The last row includes linker layout
changes as well. File Manager now builds the Neo USB backend only for Neo,
and the Intel probe driver lives with the research probe.

Per-file changes varied by model. For example, disabling ordinary inlining in Usb.c saved 470 bytes
on AS3000 and cost 12 on Neo. Keep the ordinary optimizer settings. The
shared byte reader preserves volatile byte accesses at odd addresses and
eliminates repeated function calls. The USB tests use named symbols for
reset and I2C status, independent of the removed statistics layout.
