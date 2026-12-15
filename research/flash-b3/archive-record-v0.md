# Version-zero file archives

FileManager uses fixed `F100` native removed-app envelopes for file versions.
The ID identifies the kind, not the codec, release or individual file. Repeated
IDs are intentional: native enumeration skips these envelopes. Version, codec
and layout are explicit bytes. `F101`..`F103` remain reserved for future kinds.

All integers are big endian. The native header occupies 136 bytes (`0x88`),
followed by any remaining payload and an even-aligned `CAFEFEED` footer.
Layout 0 uses `(136 + stored + 5) & ~1` bytes. See [inline layout](#inline-layout)
for layout 1. Padding is FF. The callback offset at
`0x84` remains `0x88`; no executable callback is stored or called.

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 00 | 24 | Native magic, size, zero RAM/settings, FE removed flags, F100 ID, zero language |
| 18 | 4 | FMA0 format magic |
| 1C | 4 | Version 0, codec 0 raw, layout 0 contiguous or 1 inline, live FF/deleted 7F |
| 20 | 4 | Owner ID, original native group, required flags (zero) |
| 24 | 12 | Decoded extent, stored extent, decoded CRC32 |
| 30 | 4 | Header CRC32 |
| 34 | 8 | Nonzero serial, stored CRC32 |
| 3C | 20 | Native current/saved lengths, historical capacity, reservation, position |
| 50 | 8 | Seven password bytes, opaque native byte |
| 58 | 20 | Native flags, sixteen name bytes |
| 6C | 4 | Original ID and tag (provenance) |
| 70 | 20 | Inline payload prefix in layout 1 |
| 84 | 4 | Fixed callback offset 88 |
| 88 | variable | Stored bytes after any inline prefix |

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

## Publication and interruption

Payload, header excluding its signature, and footer are programmed and verified
before the four-byte native signature is published last. Interrupted writes stop
the native scanner at the previous tail. They never remove the RAM original.
A later append cannot overwrite programmed orphan bytes, or land the next scanner
header on their embedded contents: four FF bytes remain before any nonblank tail.
Deletion only clears the independent live byte. Erasing/reclaiming is a separate
compaction operation; it is not yet wired into this stage of the UI.

Archive moves delete RAM only after verified publication. Unarchive deletes its
archive source only after verified restoration. Replacement removes the old RAM
file before allocation; interruption can therefore leave it missing or empty,
while the archive remains recoverable. There is no claim of atomic RAM replacement.
Passwords follow native device protection and are not encryption.

## Workspace and UI

Explicit prototype setup reserves two journal banks and one scratch sector in
three verified blank maximum-size physical sectors. Nonblank trailing legacy ROM
or smaller boot sectors are preserved and excluded too. The resulting reservation
can exceed three sectors. The first 136 bytes of both journal banks stay FF as a
permanent scanner gate; the bootstrap locates journal images at bank + `0x88`.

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

## Inline layout

New records set layout 1. The first `min(stored, 20)` payload bytes occupy
70..83 hex; any remainder begins at 88 hex. Callback bytes 84..87 are never
payload, and the footer/padding never belongs to the logical byte stream.
The physical size is `(136 + max(stored - 20, 0) + 5) & ~1`.
Layout 0 remains readable and uses the original contiguous size formula.
Both were specified before release, so the format version remains zero.

Span-based reads and CRC verification traverse the inline prefix and external
body without exposing the intervening callback slot. The header CRC covers the
inline bytes too. Publication still programs the signature last, after verifying
both spans, metadata and footer. Odd and zero lengths preserve even native
boundaries. Firmware-free goldens cover both layouts, offsets on either side
of 19/20, empty/odd/large extents and corruption; byte-cut tests cover every
programmed boundary with the reduced physical size. Native round-trip and
interruption acceptance uses the inline layout on both models.
