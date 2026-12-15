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
| 1C | 4 | Version 0, codec 0 raw or 1 Huffman, layout 0 contiguous or 1 inline, live FF/deleted 7F |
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

## Huffman codec

Codec 1 uses a canonical Huffman dictionary: sixteen big-endian 16-bit counts
for widths 0..15 (count zero must be zero), followed by the symbols ordered by
width, then ascending byte value within each width. MSB-first code bits follow;
unused low bits in the last byte must be zero. Counts must describe a complete
prefix tree, except a single symbol has the one-bit code zero. Duplicate symbols,
oversubscription, incomplete other trees, extra bytes and truncation are errors.
Both physical layouts work; only decoded bytes are restored to native file RAM.

The encoder uses a bounded stack tree, then exact encoding/count/CRC before any
NOR write. It chooses Huffman only when the complete even-aligned record is
smaller than raw. Tiny, high-entropy and excessive-depth inputs fall back to raw;
there is no forced expansion and no length-limiting heuristic initially. The
source histogram establishes the decoded CRC; the count/CRC pass also captures
the inline prefix and exact stored size. The emission pass streams through a
256-byte flash sink. This deliberately uses up to three source passes so size,
checksums and metadata are known before publication. USB compressed uploads are
still deferred: the input here is an existing seekable native RAM file.

The tree builder's pinned frame is 3,204 bytes and returns before flash emission.
The caller's encoding table is transient too. Backup's frame is 1,484 bytes;
the decoder uses a transient 8-bit lookup plus canonical slow paths, with restore
at 1,304 bytes. No writable codec globals or heap calls exist. A conservative
native stack preflight precedes tree construction; the flash worker retains its
independent low-stack check. Compiler budget checks run in firmware-free CI.
Compression itself executes from ROM between synchronous RAM-worker calls, after
the chip has returned to read-array mode; the whole encoder need not run in RAM.

An independent Python canonical implementation agrees byte-for-byte on empty,
tiny, prose, native gap-byte, uniform, random and excessive-depth fixtures, plus
threshold lengths. Stored and decoded CRCs are independently verified. Malformed
dictionaries, trailing padding/bytes and exact streaming output bounds are tested.
The host power-cut matrix also interrupts every compressed programmed byte.

Native 128-KiB repeated-byte data stores in 16,417 bytes; a second distribution
exercises widths above eight and stores in 16,551 bytes. Decoder time is about
2.64 s on AS3000 and 1.27 s on Neo in MAME for either distribution; verification
(including CRC work) is about 5.93/2.86 s. These are emulated guest-time measurements,
not physical benchmarks. The initial uncached decoder took 15.86/7.65 s on the
same repeated-byte fixture. Both optimized distributions pass native allocation,
metadata, witness-file and complete-NOR round-trip checks.

The native constrained-stack acceptance also passes on both models. A read tap
proves compression is never entered, a write tap forbids every NOR command, and
subsequent ordinary-stack calls verify both the source and witness file CRCs.
Raw and compressed payloads each pass all fourteen native interruption/restart
cases, and both platform archive dialog suites pass with raw fallback enabled.
