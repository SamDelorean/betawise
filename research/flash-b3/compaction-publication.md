# Dwn4 compaction

File Manager contains the RAM worker at offset 464. The 208 erased bytes at
offset 256 accommodate one 80-byte descriptor aligned to a 128-byte scan
position for every even applet address. No extra applet, log or bank is
allocated. The sole reserved erase unit is scratch.

Before publishing, walk the native chain, preserve the original order and
include live F100 records even though the ROM sees them as disabled. Hash
the packed image with the reservation normalized to FF. The descriptor
binds the original extent, packed File Manager offset, packed length, IEEE
CRC-32, worker parts, four legal descriptor locations and a 15-bit sample.
A separate bit selects applet activation. Verify the first 78 bytes before
writing the commit unit. A compatible interrupted publication can be retried.

## Interrupted publication

An archive edit or abandoned activation can leave a prefix that needs a
zero-to-one change. In that case **C** prepares both repair and compaction
before asking for confirmation. Warn about the actual move's RAM effects.
Reject committed records and changes outside the aligned 80-byte slot.
Recheck the plan and power, erase scratch, then copy the original sector
through RAM with the slot and first four bytes erased. Check power again
and publish a retirement-only descriptor in the scratch slot, commit last.
An interruption before commit leaves the original intact. Confirm scratch
cleanup and retry, even if a bounded abandoned upload also occupies the tail.

The reserved sample value FFFF selects repair. Both worker fragments use
the original layout. The first site field saves the sector's first four
bytes so the scratch copy cannot extend a full native chain. If the slot
itself starts the sector, its replacement bytes are FF and the scratch
descriptor starts with Dwn4. The CRC covers the unchanged image through a
sector boundary including the reservation normalized to FF. Equal output
and old extents prevent tail cleanup. The worker verifies the substituted
image before erasing the original, restores the sector and its first four
bytes, verifies the result and erases scratch. It leaves RAM and the
unpublished upload alone. A damaged repair copy cannot select activation.
During repair both scratch locations coincide. The redundant third site
field holds the prepared move's CRC. The worker checks the pending RAM
record against that CRC, the original site and the expected commit unit,
and rejects activation or further repair. Once scratch is erased it writes
the move descriptor, commits it last and reuses the same worker frame.
Lost or invalid RAM leaves a repaired image. A cut between commitments may
require **C** again. After commitment normal compaction recovery applies.

The top 10 KiB of RAM contain a 2 KiB workspace (including the optional
80-byte move at its end), up to 7 KiB of worker code and a 1 KiB stack.
The loader allows up to 256 bytes for entry state, leaving at least 768
bytes for calls. No applet code runs between the two operations.

## Committed operations

SmallROM scans only the bound interval. It checks the descriptor CRC, site,
commit and agreement of copies, then verifies each worker part as it copies
it to RAM. Split the worker at the destination erase boundary. Each part
can come from its old address, its new address or scratch. File Manager
may start anywhere. The boot code has no fixed worker size or checksum.

After reset, try the final image and the final image repaired with scratch.
Otherwise search from the longest possible packed prefix. Candidate suffixes
must produce the expected length, sample and full CRC. For each destination,
stage its complete filtered output in scratch before erasing it. Reconstruct
the descriptor at the new alignment. Never infer ownership from the last
non-erased byte. The old extent bounds cleanup, preserving disconnected ROM
segments. An unrecognized dirty tail can prevent compaction.

Before publication, check both warm markers and match every active RAM
directory slot against the retained IDs and addresses. If all match and
no executable moves, bit zero of the even old extent records that the
worker can leave RAM alone. The descriptor CRC protects this decision.
Mask the bit for bounds, search, progress and cleanup. Never infer this
decision from the possibly half-repaired catalog during recovery.

For activation and any other compaction, refresh the catalog by ID,
clear stale file bindings and request global initialization. Retire the
descriptor by staging its sector once more and
restoring it with the reservation erased. Erase scratch last. A power cut
after the last recognizable descriptor disappears can leave dirty scratch.
The installed bounds reserve that exact sector even if it contains arbitrary
bytes. File Manager offers a power-checked erase before writes only after
checking the native chain, installed geometry and absence of committed
descriptors. The gap must be erased except for a bounded unpublished
native body and segments identified by the firmware package. Inspection
alone never erases it. An external writer must treat disconnected data
within this reservation as disposable. CRC detects accidental errors and
does not authenticate executable input.

See [the tests](../../applets/FileManager/tests/recovery/README.md).
