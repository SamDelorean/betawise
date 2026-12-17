# Archive layout and shared compaction decisions

Design decisions, 2026-12-05. No flash writes, relocation or recovery engine
are implemented by this document. Existing physical qualification and recovery
installation gates remain in force.

## AS3000 capacity budget

The inspected System 3.01 layout covers 1 MiB, not 512 KiB. The updater's
512-KiB device catalog does not establish a shipped AS3000 configuration with
that capacity. Identify the fitted chip before selecting capacity or geometry.
See the [ROM map](rom-address-map.md) and
[manufacturer geometry cross-check](updater-chip-geometries.md).

| Allocation | CPU range, inclusive | Size |
|---|---|---:|
| SmallROM/recovery and secondary system data | 400000..407FFF | 32 KiB |
| Applets | 408000..4BFFFF | 736 KiB |
| Main firmware, including padding and trailer | 4C0000..4FFFFF | 256 KiB |
| Total | 400000..4FFFFF | 1,024 KiB |

The supplied SmallROM executable ends at 403A96 (about 14.65 KiB from
400000); that does not release the remainder of the lower 32-KiB system
allocation. Main-ROM padding is also excluded from the archive budget.

The largest physical erase sector in the researched AS3000 catalog is
128 KiB for Micron/older Intel map C. Other researched families have 64-KiB
main sectors. The budget below assumes no other applets, use of unaligned
archive ends, and one complete, exclusively owned scratch sector:

| Main-sector size | Applet allocation | Scratch | FileManager + archive |
|---|---:|---:|---:|
| 64 KiB | 736 KiB | 64 KiB | 672 KiB |
| 128 KiB | 736 KiB | 128 KiB | 608 KiB |

The previously measured prototype image was 5,246 bytes, leaving approximately
667 or 603 KiB respectively before additional code, records, recovery metadata
and collection headroom. These are upper budgets, not guaranteed live-file
capacities. Any separate permanent bootstrap reservation must also be deducted.
The sector layout must permit the complete scratch reservation; arbitrary
unused bytes totaling that size are not sufficient.

## Placement and unaligned archive ends

Normal neotools append installation does not compact existing applets. Placement
therefore remains stable until an explicit rebuild or another tool, notably
vendor Manager, moves them. First-slot placement is useful but is not required
solely for archive alignment. Do not add self-relocation just to obtain it.

The intended final design may use all archive bytes in FileManager's declared
image allocation, including ends that share sectors with code, headers, footers
or neighboring applets. Reclaiming those sectors requires a recoverable rewrite
that preserves every live byte outside the archive. It must run independently
of any executable or scanner-visible header being rewritten. Until that recovery
path is qualified, restrict writes/reclamation to independently owned complete
sectors; this decision does not authorize mixed-sector erasure today.

Both aligned and unaligned designs need durable compaction workspace. Unaligned
storage does not require an additional scratch sector solely for alignment.
Ordinary appends into erased bytes do not need a temporary sector copy.
Collection needs durable replacement space before erasing a live source;
reserving a scratch sector guarantees workspace even when the pool is otherwise
full. One workspace can serve serialized archive and applet compaction if its
metadata and committed contents survive either operation. Size it for the
largest physical sector to be rewritten, potentially 128 KiB.

With whole-sector-only storage, excluded fringes can hold immutable resources
such as fonts, conversion tables or help text through placement-aware packaging.
Appending those resources before the pool alone does not recover the alignment
allowance. Finite append-only hints are also possible, but cannot be recycled
independently. Relocation changes sector boundaries: preserve/migrate required
resources and never make fringe hints the sole authoritative recovery journal.

## Shared compaction, separate retention policy

Use one recoverable sector rewrite engine for archive collection and applet
compaction, with independently selectable scopes:

* If applets have not changed, archive collection need only rewrite affected
  archive sectors, including boundary sectors when supported.
* If applet compaction moves FileManager, offer archive collection in the same
  transaction. Packing retained records directly into the replacement avoids
  copying dead records and collecting the same sectors again afterward.
* If only later applets move, archive collection is optional. Do not rewrite
  unrelated sectors merely to make every compaction global.

Physical compaction must preserve every retained historical version. Archive
collection may reclaim incomplete records, deleted records and versions already
eligible for removal under the selected retention policy. Deleting additional
history requires an explicit user retention choice; moving FileManager is not
permission to discard restore points.

Before erasing a destination with live contents, durably stage and verify its
replacement and commit a descriptor sufficient for independent recovery.
Release the scratch copy only after destination verification. Do not infer
progress solely from equal blocks, erased-looking bytes or broken applet chains.
Normal boot must not scan a torn header while a pending transaction needs repair.

Our journal protects our transactions, not vendor Manager's independent
compaction automatically. Compatibility requires establishing how Manager moves
the image and preserves archive contents, scratch ownership and recovery state.

## Implementation gates

Implement the record format, shared rewrite engine and restart/fault-injection
tests before mixed-sector writes or on-device applet relocation. The current
narrow B3 command fixture is not sufficient interruption qualification.
The AS3000 On/Off test demonstrates that masking interrupts does not prevent
shutdown; all erase/program transactions must tolerate interruption.

A pre-scanner recovery bootstrap remains required for rewriting executable code
or scanner-visible headers. SmallROM-local recovery is a candidate, not an
approved installer: physical tail availability, interrupted hook installation,
boot/wake coverage and end-to-end vendor repair remain unresolved. See
[SmallROM placement](smallrom-recovery.md),
[boot-hook tests](recovery-hook/README.md) and
[power-button findings](shutdown-and-interrupts.md).

Validation: checked the capacity arithmetic against the recorded ROM ranges and
device maps; reviewed the document diff. No runtime behavior changed or device
test was performed for these decisions.

## First placement and conditional workspace follow-up (2026-12-14)

First placement has a recovery benefit separate from alignment savings: a
SmallROM bootstrap plus an independently findable, verified scratch copy can
restore FileManager while its own sector/header is unavailable. First placement
also avoids earlier third-party applets at the leading boundary, provided the
actual sector geometry excludes system firmware. The trailing boundary still
needs ownership or preservation of any neighbors. Initial self-relocation is
not implemented or required by this observation.

A declared applet length that is a multiple of the sector size does not align
its end if its start is misaligned. AS3000 applets begin at 408000, offset 32 KiB;
Neo 3.15 normally begins at 470000, aligned for 64-KiB sectors but not 128-KiB
sectors. Compute absolute sector boundaries from the identified chip geometry.
Capacity variants can instead advertise usable archive capacity, with code,
alignment allowance and any reserved workspace reflected in the image size.
An extra alignment allowance is not automatically an extra empty scratch sector.

A conditional-workspace variant could borrow a complete free applet-tail sector
only when collection begins, instead of keeping a permanent dedicated scratch
sector. This makes more flash available to installed applets between operations,
but collection must refuse when no suitable durable workspace exists. During a
transaction the borrowed sector is exclusively owned until completion. It must
be in the applet allocation, not the physical chip tail occupied by System on
AS3000. Sum-of-holes or erased-looking bytes alone does not prove availability.

Applet compaction can consolidate deleted extents into a sufficiently large
free tail, but that compaction itself needs durable replacement workspace.
Do not promise to bootstrap it from a completely full fragmented allocation
using RAM alone. A complete sector containing only discarded data may supply
workspace; otherwise another existing erased archive sector, reserved workspace,
or a host backup/erase/reinstall operation is needed. Permanent reservation
provides a progress guarantee; conditional borrowing provides a capacity benefit
with a possible user-visible refusal. This is an alternative under discussion,
not a replacement of the earlier guaranteed-workspace policy or implemented
compaction behavior.
