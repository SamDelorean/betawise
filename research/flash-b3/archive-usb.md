# Archive USB volume

MTP and PTP expose storage 00020001 alongside the ordinary RAM volume.
Public native backups are read-only `.fma` envelopes named by serial,
owner and filename. In read/write mode, Archive accepts `.gz` objects
even when the archive starts empty. Enable Applets mode separately.
Only one of these volumes can write shared flash in a given session.

## Gzip files

SendObjectInfo supplies a known length and a unique printable ASCII name
of 4 to 39 characters including `.gz`. Matching ignores ASCII case. Leading
dots or spaces, path separators, brackets and reserved filename punctuation
are rejected. The parent must be the storage root. Capacity reflects the
shared pool excluding scratch. Free space is the largest appendable payload
after envelope overhead, alignment and any interrupted tail.

SendObject checks the declared length and initial gzip signature, method
and reserved flags. Before streaming, it programs the aligned native record
length at offset 4 followed by the zero RAM size at offset 8. The flash
worker verifies each byte or word before advancing. SendObject compares
each payload chunk against NOR and accumulates a CRC32. The rest of the
header and the footer follow the payload. The native signature commits
the record last. Duplicate uploads cannot replace a file.

Compaction can reclaim a cancelled transfer. With the signature and RAM
size still erased, only the length could have been programmed. Compaction
accounts for the first eight bytes and checks the remaining sector for
unexpected data. Once any RAM-size byte changes, the length was fully
written and bounds the whole preflighted record. A payload without a
length provides no such bound and is refused.

GetObject checks the stored CRC and returns the original gzip bytes.
DeleteObject marks only gzip objects deleted. Reclaim space locally with C.

This storage path supports objects larger than file RAM. Successful upload
does not certify a valid DEFLATE stream or readable text. On local restore
a bounded counting pass checks member boundaries, lengths and distances.
The second pass inflates into a new editor file with a separate 32 KiB
history range per member, using the output itself for back references.
It verifies each member CRC before in-place UTF-8 conversion. Invalid
data or unsupported text discards the new file. Existing files are never
replaced by this path. The archive remains available on failure.

## Native backups

Export does not stage/decompress the file into RAM. Header and chain membership
are checked for every requested handle; stored/decoded checksums are verified
before GetObject begins. The transfer streams the physical envelope directly.
Protected, deleted and malformed records are omitted. A valid-looking header
inside a payload, after a chain gap or outside the installation region is not an
object. Invalid handles cannot read arbitrary ROM. A damaged body produces an
error before a data container is emitted.

Archive handles use a separate address namespace and a sequential enumeration
cursor, rather than reserving a handle array per version. The existing mutable
RAM handle limit does not limit archives; a 1000-record fixture checks repeated
full enumeration. Transfers use the normal 8-byte AS3000 or 64-byte Neo endpoints.
The storage is flat; RAM folders cannot be parents of archive objects.

Read-only sessions show the volume when public objects exist. The reported
capacity is the sum of their envelope sizes and free space is zero.

Read-only discovery does not require an installed bootstrap or spare scratch
sectors. Existing envelopes can be exported after the recovery hook disappears,
provided the native chain and firmware layout are valid. That fallback grants
no provisioning/writing authority: its store is explicitly read-only, and the
append, delete and compaction entry points reject it. USB connection
never offers or installs recovery automatically. Local backups use the on-device flash ownership checks.

[unpack-archive.py](../../applets/FileManager/tools/unpack-archive.py) uses only Python's standard library
to verify a downloaded envelope and produce native `.raw` bytes plus a JSON
metadata sidecar. It handles raw and DEFLATE payloads in the contiguous layout,
including checksums, dictionary/padding bounds and native metadata. It never
overwrites existing outputs. These native bytes include saved editor/gap data;
they are not an AlphaWord/BetaWriter text conversion. Password metadata is not
encryption. USB import of native envelopes is unsupported.

## Qualification

`tests/check-usb.py` tests both packet sizes, personalities and access modes,
exact exports, filters, protected/deleted/damaged records, forged handles,
1000-handle cursor traversal, cross-storage parents, checksum errors and stale
state reset. Gzip cases cover size limits, faults, collisions and deletion.
`tests/archive/check-gzip.py` checks editor restore and failure cleanup on
both emulated devices. `tests/archive/check.py` includes independent unpack goldens,
malformed inputs and read-only store write refusal.

Both native USB suites install independent archive wire fixtures in disposable
NOR without a bootstrap. They exercise both codecs over real emulated
controllers, retain native file-transfer/callback/IRQ tests, account separately
for disabled archive records and removed applets, and compare the entire NOR
image after exit. Native archives require no extra applet slots. The tests pin
the image bytes for all cases so a later workspace rebuild cannot silently
change the tested applet.
