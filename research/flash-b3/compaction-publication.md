# Compaction publication and follow-up

FileManager compacts the native chain in physical order, retaining live ordinary
applets and live F100 records. Ordinary removed applets and validated deleted
archive records disappear. Unknown private records and damaged archive metadata
remain opaque and retained. Logical catalog order is kept independently of
physical order; holes or mismatching live entries abort before writes.

The planner computes exact target CRCs and compares every destination byte.
Unchanged sectors need no erase or rewrite. Parts stream into one verified
scratch sector; prepared/applied receipts precede target erase/scratch reuse.
The planner preserves unknown trailing bytes in the last touched sector at their
original addresses. Unowned nonblank tails are never inferred to be garbage.

Before every archive append, an FRP1 receipt bounds its physical allocation.
Its 32 big-endian bytes are magic, generation, address, length, header CRC,
decoded CRC, kind/owner and CRC of the first 28 bytes. Body/checksum precede the
magic. Torn slots are consumed, never rewritten. Each bank's last 8192 bytes
hold 256 slots; the first 136 bytes remain FF scanner gates forever. Receipt
identity follows the newest committed journal generation. Full logs rotate with
a completed no-op checkpoint, preserving the old bank until successor commit.
A retry at the same blank address uses the last valid receipt, not an earlier
attempt's size. No append begins without a verified receipt.

Journal publication first streams/counts the metadata CRC without flash writes.
It marks the previous completed bank RETIRING, erases the peer, streams metadata
and capsule with COMT absent, validates/readbacks both, then programs COMT last.
A retirement receipt authorizes ignoring an interrupted peer erase. Without
that authority malformed committed banks are refused. No full-sector buffer or
persistent codec/planner workspace is allocated. The initial planner bounds are
64 target sectors, 512 source spans and 4096 native mirror descriptors, plus the
actual bank/capsule/log capacity. Excessive fragmentation or metadata is refused
during read-only preparation, before the user confirms or journal wear occurs.

The ordinary applet jumps through a small fresh-stack RAM trampoline. It never
returns to its possibly moved caller. The immutable SmallROM bootstrap loads the
replaceable capsule, which runs with interrupts masked and calls no ROM/A5 code.
Its private RAM display updates between read-array operations. Both native LCD
drivers are independently tested at empty/half/full progress; Neo validation
checks every pixel and controller state from three equal RAM samples, with the
native cursor hidden/restored through firmware and guest scratch/registers saved.

Plan version one adds a bounded mirror-descriptor list and optional follow-up
backup identity after the native catalog. Handoff validates descriptor IDs,
clears bindings to discarded A5 state, repairs the catalog, requests ordinary
INIT, restores the startup preference and acknowledges ROM completion. Normal
native startup snapshots current lengths, compacts file RAM and clears clipboard
and saved undo tails. It preserves current file bytes, passwords, positions and
file ownership. Archived versions retain their original full current/saved
extents. User warnings say apps restart and undo/clipboard are cleared.

A requested post-cleanup backup temporarily selects FileManager as startup.
Its durable identity includes owner, file ID, current extent/CRC, normalized
native semantics and expected serial. Resume recognizes a matching published
version before appending; a mismatching/missing source is never deleted. Archive
(move) deletes RAM only after verified publication. Finalization restores the
prior startup if still owned and moves ACK to RETIRING. Subsequent boot skips
finished target CRCs: a follow-up append may legitimately change those sectors.
Failure leaves verified copies and reports the incomplete request. Lost RAM does
not manufacture a replacement file or attempt to restore A5 state.

## Reproducible qualification

Use disposable pinned AS3000 and Neo 3.15 ROM/NVRAM fixtures only:

- `python3 applets/FileManager/tests/archive/check.py`: independent receipt
  CRC/wire, every publication byte and every single-bit corruption, codec and
  native-record bounds, streaming and host NOR cuts.
- `python3 applets/FileManager/tests/compaction/run.py --all-cuts`: actual normal
  applet publisher, running-code relocation, archive packing, retained file
  bytes and an independent whole-NOR packing oracle at durable cut boundaries.
- Add `--action 1` or `--action 2` for post-restart backup/archive semantics.
- `python3 applets/FileManager/tests/compaction-limits/run.py`: 1100 alternating
  live/deleted records exceed the initial span bound; rejection changes no NOR.
- `python3 applets/FileManager/tests/journal/run.py`: all 256 slots, native
  checkpoint rollover, generation change, exact receipt fields and whole NOR.
- `python3 applets/FileManager/tests/recovery-display/run.py`: RAM-only progress
  LCD acceptance, no NOR commands, preserved cursor/register/scratch contract.
- `python3 applets/FileManager/tests/recovery/boot.py`: independent malformed
  plans, torn state/erase/program, retained/lost RAM and startup handoff matrix.

MAME power cuts model durable command boundaries and deliberately torn bytes;
they do not qualify physical brownout behavior or a torn SmallROM activation.
The one-time hook installation still has its documented manual-service risk.
