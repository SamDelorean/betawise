# FileManager archive implementation plan

## Format decision

Each private ID identifies a record kind. Multiple records can share an ID.

| ID | Kind |
| --- | --- |
| `F100` | File version |
| `F101` | Snapshot manifest (reserved) |
| `F102` | Persistent settings (reserved) |
| `F103` | Delta (reserved) |

Each record stores separate
archive-format version, codec and payload-layout flags. Start at format zero
and codec zero (raw); reserve Huffman and LZSS codec values. Format version is
independent of the FileManager release.
Keep a header checksum, logical payload checksum, exact stored/decoded extents,
and a separate archive deletion marker. Native removed flags remain set for
all archive envelopes, including archive-live records.

Retain the 136-byte native header prefix and four-byte footer. Keep its
nonzero bounded callback offset fixed; archive records contain no callback
code. The metadata includes owner ID, native group and tag, original 16-byte
NUL-terminated name, password, persistent flags/opaque byte, current/saved
lengths, capacity/reservation and relevant position. RAM pointers are not
restored verbatim. The exact meaningful raw extent, including editor gap/undo
semantics, must be qualified by round trips before claiming lossless backup.

Initially store the payload at offset `0x88`. Reserve a layout flag for a
later inline prefix before the callback-offset slot. Codec/checksum interfaces
consume logical payload spans, excluding native header fields and the footer.
Contiguous/interleaved layouts share version zero if defined before release;
unknown required layout flags are rejected. Raw is always a supported codec.

## Staged implementation and commits

Use disposable MAME sessions for each step. The [flash worker tests](../../applets/FileManager/tests/flash-engine/README.md)
cover the first step. Hardware programming remains unqualified.

1. **Private flash engine.** Parameterized Intel/AMD command families, bus
   widths/lanes, validated geometry and explicit ownership; transient PIC worker
   copied to the stack. Audit relocations and helper dependencies. Verify odd
   writes, unchanged data, preflight failure, geometry transitions, status errors,
   late/stuck polling, read-array restoration and SR/CSA preservation.
2. **Recovery contract and compaction prototype.** Prove journal commit/retry,
   scratch reuse, multi-sector movement, FileManager-copy availability, catalog
   repair, prior-startup restoration and final INIT before freezing bootstrap.
   Find recovery state without depending on an intact applet chain. Keep a
   complete verified recovery image or reconstruct it before OS handoff.
   Retained A5 bases may remain valid; ROM-valued fields require repair/INIT.
   Restore the complete catalog before applet-wide INIT. Preserve full-init
   magic and file RAM. Qualify real SmallROM handoff, vendor updater and both
   retained/lost-RAM cases before introducing an installer.
3. **Installer.** Discover unique structural patterns and derive addresses
   from the current ROM; no per-version address tables. Cross-check bounds,
   writable bit transitions, blank tail and existing installation state.
   Program/verify code before enabling the hook. Treat partial activation as
   its own recovery case, and never erase a shared vendor-recovery sector.
4. **Raw archive UI.** RAM / Archive views with the native lists, verified
   archive/unarchive ordering, deletion marker and space reporting. Reserve
   recovery workspace before allowing the archive to fill. Explain Manager
   compaction/erase-all compatibility. Do not touch real flash until discovery,
   ownership and the recovery contract have qualified the operation.
5. **Inline payload spans.** Interleave only in designated unused header bytes,
   preserving the callback-offset slot. Test boundary-crossing reads, writes,
   CRC and zero/short/odd lengths against the contiguous representation.
6. **Compression.** Start with Huffman plus raw fallback. Derive exact storage
   cost from the histogram/codes. Keep transient stack budgets and bounded
   decoders; add another codec only when measurements justify it.
7. **Compaction UI.** Preflight before writes, cancellation before mutation,
   explicit applet-restart notice, safe progress boundaries and complete catalog
   restoration followed by ordinary INIT. Preserve retained files/settings;
   only deleted/unreferenced records are reclaimable. Exercise every durable
   boundary, not just the copy loop, including interrupted journal cleanup.
8. **MTP storages.** Native RAM files plus initially read-only archive export.
   Applet storage remains absent until enabled. Report physical free space.
   Avoid waiting indefinitely for on-device confirmation during host commands.
   Direct compressed archive uploads are deferred; bounded USB block buffering
   is a separate acceptance problem, not implicit whole-file staging.
9. **Applet installation.** Reuse allocation/write/recovery infrastructure,
   with separate native-image publication, compatibility and RAM accounting.
   Keep signature unpublished until fields/body/footer are verified. A removed
   archive envelope cannot simply be flipped live. Qualify upgrades, interrupted
   uploads, slot exhaustion, changed RAM requirements and file preservation.

## User-visible contract

Archive (move) commits/verifies before removing the RAM original. Unarchive
creates/verifies the RAM destination before removing its archive source.
Backup (copy) is distinct. Prefer separate RAM/Archive lists initially, with
versions reached from the archive view rather than cluttering active files.

Compaction messaging should say that apps restart, files are kept, and unsaved
app state may be lost. Save/quiesce state before clearing it. Flash progress
updates occur between RAM-worker calls; show an erase phase between completed
blocks unless suspend/resume or a RAM display routine has been qualified.
An On/Off notice does not prevent the AS3000 hardware power switch from acting.

Whole-device logical snapshots are later manifests over file/settings records,
not raw A5 images or a compulsory monolithic ZIP. Unchanged-record reuse precedes
delta dependencies. Raw sector scratch recovery stays independent of compression.

## Current implementation status

This document records the accepted format and revised order. Existing research
prototypes are not production installer/compactor qualification. Step 1 adds the
new engine alongside the earlier inert Intel-only driver; archive UI wiring will
replace that legacy path once the recovery/ownership policy is implemented.
