# Archive isolation, spare sectors and SmallROM-tail follow-up

Read-only investigation, 2026-12-14. No firmware, flash driver, emulator or
physical device was modified. This refines terminology and compares designs;
it does not implement an archive or authorize a recovery-hook installer.

## Two separate reservations

The archive's owned erase sectors isolate collection from executable applets,
headers/footers and system firmware. Durable collection workspace is a separate
requirement. Keeping a spare sector inside that pool satisfies both without
borrowing the applet tail or moving applets. A rotating spare need not have a
permanently fixed physical address: after the destination is committed and
verified, erase the old victim and use it as the next spare. This rotates wear
and allows local collection instead of a global rewrite of the whole archive.

The alternative discussed previously borrows a sector outside the archive at
collection time. It saves permanently reserved capacity, but availability and
transaction ownership must be established then. Owning alignment space alone
does not supply an empty spare after every usable sector has filled.

## First-slot image sizes and the footer

AS3000 starts at 408000. A 160-KiB image ends at 430000, aligned for 64-KiB
main sectors, not for 128-KiB sectors. Depending on code size and geometry,
first-slot endpoint-aligned extents follow 32+n*64 KiB or 96+n*128 KiB.
For example 96, 224, 352 KiB reach successive 128-KiB boundaries.
These are image extents, not net archive capacities; code, spare space and
record overhead must be deducted.

The native applet footer is another constraint: an image ending exactly at a
sector boundary normally puts its footer in that final sector. Erasing it can
make the applet fail validation even when all code is elsewhere. For a pool
that never requires pre-scanner recovery, keep both header/code and footer
outside the erased pool. A small trailer after the aligned pool can accomplish
that, so exact binary lengths need not be round capacity labels. Otherwise
footer repair is part of the recovery transaction. Identify geometry before
selecting either layout; do not assume all AS3000 chips have 64-KiB sectors.

## Firmware update and tail audit

The [Manager stream trace](shared-library-init/README.md) already establishes
that main-system updates use command 18 for updater entry, 16 to clear segment
maps, 17 to configure/erase segments, then count-driven 02/0B block streaming.
The host reads the entire package, not just its executable prefix. SmallROM's
RAM workers execute the physical erase/program operations. The existing
[flash caller audit](native-callers.md) identifies ordinary calibration writes
near 4003F0 and the native applet/update writers; these are distinct from an
application-initiated write to unused SmallROM tails.

The new `audit-smallrom-tails.py` hash-checks AS3000 3.01 and Neo 3.15 full and
SmallROM packages, inventories all raw four-byte tail-pointer matches at every
byte offset, and checks the rounded main-update segment maps. Their exclusive
ranges are:

| System | Declared/rounded segment ranges |
| --- | --- |
| AS3000 3.01 | 4C0000..500000; 404000..407C00 |
| Neo 3.15 | 410000..470000; 406000..406400; 5FFC00..600000 |

None declares programming into the physical tails the user measured as FF:
403A96..404000 and 40581A..406000. AS3000 has three raw matches that cross
instruction operands/opcodes; Neo has five across its two packages, comprising
resource/numeric data and stack-adjustment instructions. Two odd-byte matches
are overlaps with IEEE doubles representing 100.0. None is an established
direct memory reference into the candidate tail. No ordinary runtime storage
use of either tail was identified in this bounded review.

This is stronger evidence than package omission alone, but it is not a complete
computed-pointer/write-range or integrity-check audit. Logical segment endpoints
also do not prove physical erase boundaries: apply the identified chip's map.
Main-system updating and SmallROM replacement are separate operations. A true
SmallROM replacement can erase its tail even if the package omits those bytes.
Do not call the appended bootstrap persistent across that replacement.

A fresh read-only decompilation of local NEOManager 3.9.3 (host hash already
recorded by the stream trace) confirms classifier 437530 recognizes System 3,
System 3 Neo, AlphaSmart Updater, OS 3000 Small ROM and OS 3KNeo Small ROM.
UpdaterAddApplet 4309D0 rejects classifier 1 (old standalone SmallROM) with
error 113; main system classes 0/3 use the segment-update branch. Thus merely
finding standalone SmallROM files does not establish a working self-replacement
workflow. Full SmallROM migration/self-replacement and end-to-end repair remain
unqualified; the old updater/reverter is a separate image with separate code.

Reproduce the bounded checks from `betawise/`:

```
python3 research/flash-b3/audit-smallrom-tails.py
python3 research/flash-b3/audit-native-callers.py
```

## Other systems and practical alternatives

Primary sources consulted 2026-12-14:

* [TI's GarbageCollect explanation](https://education.ti.com/en/customer-support/knowledge-base/ti-83-84-plus-family/general-information/11979)
  distinguishes logical free archive space from physical availability: removed
  variables become reusable after collection rearranges retained variables.
  It documents user-visible collection, not a complete power-failure algorithm.
* [Zephyr NVS](https://docs.zephyrproject.org/latest/services/storage/nvs/nvs.html)
  uses a circular sector log, copies retained ID/data pairs before erasure,
  keeps one sector empty, and writes data before committing metadata. This is
  a useful architectural model, not a claim that NVS is a drop-in file archive
  or handles our sector sizes and large records unchanged.
* [littlefs design](https://github.com/littlefs-project/littlefs/blob/master/DESIGN.md)
  and [format](https://github.com/littlefs-project/littlefs/blob/master/SPEC.md)
  combine appendable metadata logs, two-block metadata pairs and copy-on-write
  file data. At physical erase sizes of 64/128 KiB, a metadata pair spans
  128/256 KiB of allocated physical blocks. Measure real utilization, code size
  and workload behavior before choosing it for a small AS3000 archive.
* [Espressif's SPIFFS documentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/spiffs.html)
  reports roughly 75% reliable utilization, potentially long collection near
  full, and possible corruption on power loss. It is not an attractive default
  for this interruption-sensitive archive.

Reasonable options are:

| Design | Benefit | Main cost |
| --- | --- | --- |
| Owned sector log with rotating spare | File-level versions, local collection, applets untouched | One sector of spare capacity plus metadata/headroom |
| Two alternating complete archive banks | Simple generation selection; prior committed bank survives new-bank construction | Approximately half the pool usable for each complete generation |
| Append until full, export/reset | Small first implementation; no live-data collector | Reset discards archive unless exported; no automatic reclamation |
| littlefs inside owned sectors | Existing general filesystem and power-loss design | Integration and potentially expensive allocation at our erase sizes |

Preferred next implementation direction: owned whole-sector archive pool,
chunked append-only file/version records, independently validated commits,
rebuildable indexing and a rotating spare. Keep archive capacity labels separate
from packaging overhead. Applet compaction and SmallROM boot recovery can remain
separate additions because ordinary archive collection would erase no applet
code or scanner-visible metadata. Compression and bounded deltas can improve
payload utilization but do not replace durable workspace; retained base versions
must remain available while any live delta depends on them.

Validation: both hash-pinned tail/update-map and native-caller audits passed.
External comparisons use the primary documentation above. No emulator flash
transaction, firmware-free applet regression or pre-commit clean/build/check-all
was run for this documentation/read-only-audit change; no commit was requested.
