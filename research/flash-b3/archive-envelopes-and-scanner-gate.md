# Per-file archive envelopes and a scanner gate

This early prototype tests scanner behavior. For FileManager's actual
record layout, see [archive record v0](archive-record-v0.md).

## Scope and result

The emulator-only experiment lives in
[`archive-envelopes`](../../applets/FileManager/tests/archive-envelopes/).
It uses the pinned AS3000 3.01 and Neo 3.15 firmware and native NOR devices.
SmallROM and main firmware remain byte-identical to the vendor inputs.
No physical-device installer or production archive service is added.

One archived file can occupy one structurally valid **removed** applet image.
The scanner skips registration but follows its extent to the next image.
Forty such images with the same ID followed by a live image work on both ROMs;
they consume no applet directory slots. Hidden live images still register.
The ordinary disable/context-lock mask is separate RAM state associated with
registered directory indexes, not an on-flash substitute for removal. See
[applet masks](../syscalls/applet/README.md#slots-152156-and-158161-masks-and-resources).

Our collector must distinguish an archived live file from an archive deletion
using private metadata. Both look removed to the vendor scanner. In particular,
**vendor compaction would discard both**. This layout unifies our physical
applet/archive compaction engine, not compatibility with Manager compaction.
Erase-all also destroys archives. Existing free-flash accounting will need to
distinguish retained archive bytes from genuinely reclaimable removed images.

## What the native scanner checks

AS3000: startup `4C3038`, validator `4C3248`.
Neo 3.15: startup `4130FC`, validator `41330C`.
The generic validation runs before the strict live-flags validation.

| Field | Removed envelope requirement / experiment |
| --- | --- |
| `00` signature | Must be `C0FFEEAD`. |
| `04` total extent | Within the applet region; includes header and footer. Use an even size and guard minimum size ourselves. Native traversal does not round to 512 bytes. |
| `08` RAM request | Still checked against the arena and remaining budget. An enormous request stops traversal, including for a removed image. Use zero. |
| `0C` resource offset | Not used by these removed-image validation paths. Poisoned value passed. Keep zero in the proposed format. |
| `10` flags | High byte `FF` registers; high byte `FE` skips registration. Keep unused low bits zero. |
| `14` ID | Removed images may repeat an ID. Use a format identifier, not one unique applet ID per file. |
| `16–17` version / file count | Poisoned values passed when removed. Preserve version 1 / file count 0 instead of depending on that freedom. |
| `18–7B` name, version, language, info | Not checked by these validator paths. Use name and info for metadata, retaining conventional version/language fields. |
| `7C–83` Manager version / file storage | Poisoned values passed when removed. Keep zero for compatibility. |
| `84` callback offset | Still must be nonzero and within the region-capacity limit. A zero offset stops traversal even when removed. Supply a harmless callback. |
| `88–93` trailing words | Preserve `0,1,2`; their broader meaning remains unresolved. |
| Footer | `CAFEFEED` at end minus four **or** end minus six. If neither matches, traversal stops. |

The experiment checks real native registration, not merely a reimplementation
of the validator. A missing callback and bad footer both prevent the later
live applet from registering. No unknown-header-field compatibility guarantee
is made for other firmware or desktop software.

## Proposed header allocation

**Follow-up:** The 72-byte UTF-8 filename below was an unnecessary capability
in the first prototype, not a native file requirement. Native RAM files have
`name[16]`, NUL-terminated with at most 15 stored name bytes. A production raw
backup should retain those bytes without converting them to UTF-8, plus the
owner applet ID and semantic attributes. Neo 3.15 `FileDelete` at
`43B26A` compacts entries and `43B422–43B432` assigns sequential IDs within
the selected group. An original ID is therefore not a persistent identity and
need not be required for ordinary restore; retain group/tag semantics instead.
Applet-specific exact-state restore may impose additional ordering rules.
Preserve the full native tag: `FileInfo_t.tag` and `FileAccessTag` are 16-bit,
despite the original experiment allocating only one byte. Preserve passwords
separately as well if the archive promises to restore password protection.

The `compact-header` native case additionally passes on both models with a
**136-byte (`88` hex) fixed header span**, an eight-byte reply-zero callback
at `88`, and footer at `90`: 148 bytes total for an empty envelope. This omits
the SDK's three trailing words. The scanner needs the callback field at `84`,
so merely packing the handful of meaningful fields into a 20-byte structure
will not work. The optional name/description region still occupies address
space, but can hold filename, owner, native flags, codec/lengths and checksums.
There is no need to preserve a human-readable applet description. This result
qualifies the native removed-image scanner only, not arbitrary desktop parsers.

A dedicated deletion bit in those already available bytes costs no additional
flash. Prefer it to overwriting the first filename byte: it preserves diagnostic
metadata and lets the checksum exclude only the intentional mutable bit. A
zero first filename byte can be our own tombstone convention, but should not
depend on the native filesystem rejecting every empty name. CRC32 over immutable
metadata and stored data is a reasonable corruption detector; it does not repair
bits or replace the recovery journal and publication protocol. Validate bounded
lengths before checksumming or decompressing. Preserve semantic file flags,
not transient conversion-in-progress state, RAM addresses or cached I/O state.

The original encoder below remains a historical format experiment; a compact
production format has not been frozen or wired into FileManager.

Further qualification: `no-callback-code` passes on both models with only the
136-byte header and four-byte footer (140 bytes total). The nonzero callback
offset `88` points at the footer, which is deliberately not executable code.
The removed envelope never dispatches it. Zero is rejected by the validator;
the field is header-relative, not an absolute RAM pointer. Thus the earlier
eight-byte callback is defensive convenience, not a native scanner requirement.
The subsequent `outside-entry` case passes with a 140-byte image and callback
offset `1000` hex on both ROMs. The offset is limited by the whole applet-region
capacity, not the individual image size; the validator also does not require
the resulting target to lie in the individual image. This is a native validation
weakness, not permission to use such a target in a live executable applet.

Capacity, reservation, saved length and position are useful scalar restore
metadata, even though the new allocator must recreate the storage and pointers.
Preserving the original 72-byte record is possible; restoring it verbatim is
not. Archive native document bytes and meaningful internal layout/gap state,
not merely converted text. Unused allocation slack should be distinguished from
meaningful document representation before deciding whether to retain its bytes.
Slot tags should be retained as provenance but applied according to restore
policy: per-file restore must not blindly steal a slot now occupied by another
document, whereas a coordinated full restore can reconstruct the old mapping.
Tags are not universally editor slot numbers: Fizmo's story lookup in
`applets/Fizmo/storage.c` uses `FileFindByTag(5A33)`. Generic restoration must
retain applet-defined tags; an editor-aware replacement should instead preserve
the destination's current slot binding and refresh its editor state. Gap removal
may be a lossless owner-specific encoding, but stripping formatting is a lossy
text-export policy and should not be the default archive representation.
BetaWriter's HistoryStorage subsystem writes history records into the native
file, so stripping undo would require an owner-aware transformation rather
than merely excluding applet RAM. A normalized format must explicitly define
whether those records survive and reconstruct a valid editor file on restore.

Compression remains a codec-selection experiment. A raw-or-LZSS/LZ77 format
is a reasonable small implementation to compare with raw DEFLATE. DEFLATE
combines LZ77 and Huffman coding ([RFC 1951](https://www.rfc-editor.org/rfc/rfc1951.html)).
The gzip wrapper adds at least 18 bytes for its fixed header/trailer and
duplicates length/checksum information already available here
([RFC 1952](https://www.rfc-editor.org/rfc/rfc1952.html)). It is useful for
interchange but need not be the internal record framing. Always retain a raw
codec when compression does not save space. Actual 68000 encoder/decoder costs
and ratios on native documents still need measurement; RLE alone should not
be assumed to compress ordinary prose well.

[`Envelope.py`](../../applets/FileManager/tests/archive-envelopes/Envelope.py)
round-trips raw payloads and verifies their CRC. This is a format prototype,
not a frozen on-device ABI. All integer fields are big-endian.

| Location | Contents |
| --- | --- |
| `14` | Shared archive identifier `F100`; duplicate removed identifiers are accepted. |
| `18–3B` | First 36 filename bytes. |
| `40–43` | Private format magic `ARF1`. |
| `44` | Format version 1. |
| `45` | State: `FF` archived live; `FE` deleted. Deletion clears one bit. |
| `46` | Original 8-bit file tag. |
| `47` | Filename byte length, 1–72. |
| `48–49` | Owner applet ID. |
| `4A–4B` | Original file ID. |
| `4C–4F` | Stored payload length. |
| `50–53` | Logical payload length; currently equal to stored length. |
| `54–57` | Payload CRC32. |
| `58–7B` | Remaining 36 filename bytes. |
| `94–9B` | Harmless reply-zero callback; never dispatched while removed. |
| `A0…` | Payload, optional byte alignment pad, then footer. |

Filename capacity is 72 **UTF-8 bytes**, not 72 arbitrary Unicode characters.
The decoder rejects corrupt payloads. Compression/delta formats need a later
format revision or explicit codec field; no UUID or generation counter is
required for this raw-file experiment. The deletion byte is not an installation
commit protocol: appending an incomplete image can still stop the native scan.
Publishing or replacing envelopes still requires the recovery transaction.

Each file costs 164 or 165 bytes beyond its payload in this conservative layout.
Envelopes need not occupy individual erase sectors. Updating/deleting an
envelope does not make its containing sector independently erasable.

## Scanner-gate experiment

A live first-slot shim precedes a removed gate extent. Its immutable header,
code and own footer are wholly in the protected first physical sector. The
gate header is there too; its footer occupies the end of a separate sector.

| Model | Protected sector | Gate footer sector | Next live image |
| --- | --- | --- | --- |
| AS3000 | `408000–420000` (96 KiB) | `420000–440000` (128 KiB) | `440000` |
| Neo 3.15 | `470000–480000` (64 KiB) | `480000–490000` (64 KiB) | `490000` |

With both accepted footer positions invalid, only the first shim registers.
A read tap proves the native scanner never reads the deliberately malformed
next header (valid magic, odd size). With the gate open, the later live image
registers and the gate itself takes no directory slot.

The repair fixture deliberately keeps the gate footer sector otherwise empty.
On `MSG_INIT`, the shim copies a position-independent worker into its own
8 KiB A5 allocation, masks interrupts, erases that sector, and publishes a new
footer. The worker verifies erase/program results and stops on errors/timeouts.
It does not attempt full applet relocation or archive compaction.

Before flash work it clears both the applet-init marker and the native
initialization-progress byte:

| Model | Applet-init marker | Init progress | Full-init marker preserved |
| --- | --- | --- | --- |
| AS3000 | `3568` | `3D6A` | `3566 = 0D89` |
| Neo 3.15 | `35F8` | `3DFA` | `35F6 = 0D89` |

These details were necessary, not optional optimizations. Leaving the applet
marker valid can skip initialization on a RAM-retaining restart. Leaving the
progress byte pointing at the shim makes the ROM treat its interrupted INIT as
a failed initializer and skip it. Clearing only the applet marker failed the
interruption test. After repair, an explicit native rescan is also necessary:
ordinary warm startup otherwise reuses the closed-gate directory. The shim
rescans, invalidates applet initialization, and jumps to native warm startup.
It never invalidates the full-init marker or enters the SmallROM updater.

Executed erase and first-footer-program commands are interruption cutpoints.
The test exits MAME and launches a fresh process with **both SRAM and NOR
retained**. Both models repair the gate, register the later applet, preserve
the full-init marker and an independent RAM canary, and leave every NOR byte
outside the footer sector unchanged. The erased/interrupted device is not
replaced with a clean fixture between processes. These are selected emulator
cutpoints, not a physical power-loss or exhaustive instruction-cut proof.

## What still blocks a production design

* This fixture starts with a closed gate. A real transaction must close and
  verify both footer alternatives before touching the tail. With RAM retained,
  cached directory entries also need pruning/rebuilding while the tail is still
  valid, before it is damaged. Do not force full initialization to get a scan:
  that path clears the file arena.
* The init marker and progress-byte changes are model-specific private ROM
  contracts. Their updates and ordering need qualification from an already
  running, populated device, not just this initialization fixture.
* A real gate sector contains journal records, not just an expendable footer.
  It must not be erased until a verified completion receipt survives elsewhere.
  A scratch sector and committed operation description are still needed.
* The immutable shim must validate the complete recovered chain before opening
  the gate. This experiment repairs a footer in front of an already valid tail;
  it does not reconstruct damaged headers or prove a general compactor.
* The gate must remain before every mutable image. Moving/removing/upgrading
  that protected root needs another recovery path or an explicit erase-all.
* A preserved RAM canary is not a populated-file filesystem preservation test.
  Native file allocation, settings and per-applet context migration need their
  own acceptance tests. Real On/Off, brownout and flash failures remain untested.

The experiment supports continuing with a protected first-slot shim plus
per-file removed envelopes. It does not yet justify installing that mechanism
on hardware or dropping SmallROM recovery as an independent alternative.

## Scan scaling and ID allocation

All removed archive envelopes can share a single recognizable ID. Native
registration never inserts them into the directory; the 40-envelope duplicate-ID
test verifies this. No per-file applet-ID allocation, lifetime counter or expanded
`F000–FEFF` range is needed. A private magic plus owner ID in metadata supplies
the identity. An archive-aware neotools implementation would have to read and
walk removed physical extents; ordinary live-directory enumeration omits them.

The `scan-0` and `scan-3840` cases time the first native scanner entry to its
return using emulated scheduler time. Each fixture has two live marker applets;
the latter inserts 3,840 structurally valid 176-byte removed envelopes. No file
payload is decompressed or checksummed by the native scanner.

| Model | No removed entries | 3,840 removed entries | Added time | Added per entry |
| --- | ---: | ---: | ---: | ---: |
| AS3000 3.01 | 0.001855875 s | 0.186655875 s | 0.184800000 s | 48.125 microseconds |
| Neo 3.15 | 0.726334282 s | 0.836805502 s | 0.110471220 s | 28.768547 microseconds |

These are MAME model timings at the fixture's native clock settings, not physical
stopwatch measurements. The Neo baseline includes fixed native setup work; it
must not be mistaken for the cost of the removed records. Ordinary warm startup
can reuse a cached directory, so not every soft restart pays for a full scan.
Larger payloads are skipped by declared extent rather than read byte-by-byte;
the entry-count cost should be similar, subject to real bus/cache behavior.
3,840 KiB of payload alone also leaves insufficient room for the Neo's existing
firmware in a 4 MiB device, even before per-file overhead or live applets.

## Relationship to the SmallROM gap

The scanner-gate fixture itself requires no SmallROM patch. Its immutable
first-slot root and gate header must survive, and it still needs committed
recovery metadata plus durable scratch for genuine sector relocation. The
gate blocks traversal; it does not supply the lost sector contents.

An independent SmallROM hook instead runs **before** the vendor scanner and can
restore a broken chain before allowing normal boot. It can load a verified RAM
recovery capsule from an owned durable location, so the entire compactor need
not fit in SmallROM. The existing [SmallROM prototype](bootstrap/README.md) uses
a 472-byte bootstrap and six-byte trampoline. Its sector-restoration capsule
is 554 bytes on AS3000 and 546 on Neo, currently stored outside SmallROM.
Together those code sizes would be 1,032 / 1,024 bytes before any new layout or
metadata requirements, compared with observed tails of 1,386 / 2,022 bytes.
Thus a small root fits and is already emulated; claiming a complete production
compactor fits would be premature. Code for additional flash families and an
install protocol may change the budget. An independent pre-scan bootstrap may
make the scanner gate unnecessary for boot recovery.

Patching the SmallROM handoff remains a separate physical installation risk.
The prior emulator qualification does not prove interruption safety while
programming that hook, or populated-RAM preservation by its fixed-address RAM
capsule. The new gate experiment does not remove those limitations.

## Reproduction and validation

From `betawise/`, with the existing pinned private firmware inputs, MAME and
`m68k-linux-gnu-*` tools:

```sh
python3 applets/FileManager/tests/archive-envelopes/run.py
```

Eighteen cases per model cover the header variants, 40 removed envelopes,
raw-file metadata, closed/open gates and three repair paths. The runner also
checks empty/odd/even payloads, long UTF-8 names, CRC rejection and one-bit
deletion in the format encoder. Runs use disposable directories,
`-noreadconfig`, CPU/RAM/NOR assertions, and no visual model or screenshot oracle.
Neo LCD state is used only to drive existing boot-dialog keys. Raw captures,
private ROM copies and logs are deleted after the run.

Result (2026-12-14): **36/36 native MAME cases passed** (the prior 34-case
run plus two targeted no-callback-code cases), including four
fresh-process interrupted-repair restarts. Python compilation and
`git diff --check` also passed. The full `make clean`, `make all`,
`make check-all` precommit sequence was not run: this change adds an isolated
research prototype, changes no production applet, and makes no commit.
