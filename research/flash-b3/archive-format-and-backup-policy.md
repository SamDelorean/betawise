# Archive records, USB streaming and backup policy

This December 2026 design comparison predates the implementation.
The [accepted format](implementation-plan.md) uses fixed IDs for record
kinds and separate version, layout and codec bytes. The packed ID and
writable USB archive below were alternatives.

## Applet ID classification

Reserving `F1xx` as a private removed-envelope family is reasonable. IDs need
not be unique per record because these envelopes never enter the live directory.
One possible encoding is `F100 | (formatVersion << 3) | codec`: eight codecs and
32 format versions. Format version means the archive on-flash ABI, not the
FileManager release number. Reserve an escape value if extended metadata is
ever needed. A two-bit codec leaves only four codecs, already consumed by raw,
Huffman, LZSS and LZ4, so a three/five split is less restrictive.

This is an organizational choice, not a large space saving: putting version and
codec in separate otherwise available header bytes is also valid and less
coupled. Avoid redundant fields unless they have a validation purpose. Record
kind (file, snapshot manifest, settings, delta) should remain separate from codec:
a delta may itself be Huffman-compressed. IDs classify records; they are not
per-file identities or snapshot/delta base locators. CRC and bounded structural
validation still apply before interpreting a record. This is a proposed private
namespace, not a globally allocated vendor ID range.

## MTP storage accounting

For RAM files, [GetStorageInfo](../../applets/FileManager/Mtp.c) (`1005`) reports native **RAM**
capacity/free space. Uploads create RAM files and use existing native text
conversion. Compression has no bearing on that store's current free-space
response. An archive volume needs separate accounting.

[USB-IF MTP 1.1](https://www.pjrc.com/tmp/Media_Transfer_Protocol.pdf), sections
5.2.2.4–5 and operation/response definitions, specifies capacity and free-byte
reporting for writable storage and supports Store_Full. ObjectCompressedSize is
the size of the transferred object's data component, not an instruction to
report the device's hidden filesystem-compressed allocation size. An exported
decompressed native/text object reports its wire length. A binary archive
bundle reports that bundle's own length.

A compressed archive should report actual allocatable physical space after
reserved journal/scratch/headroom, not multiply it by an assumed compression
ratio. This cannot promise that an arbitrary logical-size object fits.
Some clients may reject a file larger than the reported free bytes even if it
would compress well. The responder can also reject/fail a transfer with
Store_Full rather than silently truncate it. A late failure needs the same
unfinished-record cleanup and flash recovery as any interrupted append.

For predictable acceptance, preflight the known incoming size against a raw
fallback bound plus block/envelope/conversion overhead. This may refuse a
compressible object that would fit, but does not rely on an unknowable future
ratio. Opportunistic admission can try larger objects and fail if necessary;
host behavior makes that less portable and less user-friendly.

## USB input is not rewindable

An ordinary SendObject stream cannot be treated as if the device could seek
back through the host's file. The native-RAM backup path and direct-archive
upload need different approaches:

* RAM upload, then archive: the completed file is already seekable in RAM;
  ordinary frequency/count and write passes work without a second USB upload.
* Direct-to-flash archive upload: receive a small bounded block into a stack
  buffer; compute its histogram/model and exact stored size; choose compressed
  or raw; write it; reuse the buffer. Only the block is processed twice. The
  host stream is consumed once and the complete file need not fit RAM.
* A fixed Huffman codebook or streaming LZ encoder can encode without a whole
  file's histogram. Adaptive Huffman is another possibility but adds machinery
  that is not currently implemented or measured.

Per-file dynamic Huffman requires knowing frequencies before emitting its
codes: the need for that pass is separate from deciding whether compression
saves space. Blockwise Huffman resolves it, although 256 code-length bytes per
small block would be expensive. Packed/sparse codebooks, larger blocks within
the stack budget or fixed codebooks need measurement. For example, a 1 KiB
input block plus the roughly 3 KiB Huffman workspace, small output buffer and
RAM flash worker is plausible as transient stack state, but still requires a
whole-call-chain stack qualification; it is not free space or a checked budget.

Programming pauses also require USB back-pressure/NAK behavior. A RAM flash
worker must not invoke ROM USB handlers while the chip is busy. The present
codec timing tests do not qualify a simultaneous USB/flash sink.

For an initial release it is reasonable to keep archive MTP export read-only,
with ordinary uploads going to RAM. This separates reliable local backup from
the later direct-stream-to-flash problem; it is a design option, not a decision
to remove an already implemented archive upload feature (none exists).

## Individual backup and full snapshots

Provide both user actions over one underlying record system:

* Back Up File / Restore File or Version: everyday recovery of an edited,
  deleted or replaced document. Restore into an existing editor document should
  preserve its current slot binding; a saved original tag is provenance unless
  applet-specific semantics require it.
* Back Up All / Restore Snapshot: recover from RAM loss, including persistent
  settings, passwords, semantic file attributes and the snapshot's file set.
  Normal applet initialization rebuilds A5 state; this is not a raw RAM image.

Back Up All should write/reuse individual immutable file records and commit a
small snapshot manifest last. The manifest names the complete set of records
and settings representing that snapshot, including absence/deletion semantics.
An incomplete run must not masquerade as a completed full snapshot. Quiesce
and save editor state first if the result claims one consistent point in time.

Unchanged records can be reused across snapshots. The manifest makes a logical
full backup without copying every byte again. Metadata-only changes still need
representation; payload equality alone is not full-file equality. A checksum
can find unchanged candidates, but exact comparison or an explicitly accepted
collision policy is needed before treating it as identity.

Do not make all internal storage one monolithic tar/ZIP stream: that complicates
single-file restore/deletion, reuse and corruption containment. A portable
snapshot bundle is useful as an **export format**, assembled from the manifest
and files, with metadata retained for lossless restore. ZIP/tar packaging can be
added separately; ordinary MTP folder export is useful even before that.

Likely useful flows are a simple Back Up All action after a work session,
individual restore/version selection when something goes wrong, and USB export
for off-device protection. This is a product recommendation, not user-study
evidence. Keep Back Up (copy) distinct from Archive/Move (delete the RAM original
only after a verified committed flash copy). A snapshot describes which files
belonged in RAM, rather than restoring every historical archived record there.

## Compression, unchanged reuse and deltas

Compression and deltas are orthogonal. Compression reduces redundancy within a
payload. A delta represents changes relative to an older committed version;
compressing that recipe can save additional space. Reusing an entirely unchanged
record is simpler still and should come before delta machinery.

A prefix/suffix splice (copy unchanged prefix, replace the middle, copy suffix)
is cheap and effective for an append or one localized edit. Scattered edits,
internal gap movement, changing undo records and metadata offsets can make it
poor. Editor-aware lossless normalization can improve diff stability; stripping
formatting is a separate lossy policy. Choose a full compressed record whenever
the complete delta-plus-framing cost is not worthwhile.

Every delta needs an unambiguous committed base locator and reconstructed size
and checksum. A native file ID or the reused F1xx format ID is not that locator.
Compaction must retain dependent bases and either preserve their identity or
rewrite/remap locators. Deleting an old visible version cannot reclaim its
payload while a retained version still depends on it.

Bound delta depth by real stack, restore time and intermediate-size constraints.
A periodic compressed full checkpoint bounds dependencies; it may be preferable
to a slightly smaller delta. Stack-only restoration cannot assume room for two
complete files or an unbounded collection of nested decoder states. Streaming
splice application or in-place reconstruction can help, but needs its own tests.

Version history is useful for undoing accidental edits as well as retaining
multiple backup points cheaply. It does **not** replace the physical erase/program
recovery journal. That low-level mechanism should restore raw sector images so
the minimal bootstrap need not understand Huffman, snapshots or delta chains.

Recommended sequence: individual full records plus manifest snapshots and
unchanged-record reuse; compression with raw fallback; then optional bounded
deltas after measurements on actual native editor histories. Initial full
records can already be compressed; the ordering describes dependency complexity,
not a requirement to delay the existing compression prototype.
