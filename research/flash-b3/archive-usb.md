# Read-only archive USB volume

The ordinary RAM volume retains its existing native text conversions and optional
advanced raw aliases. When public live archive records exist, FileManager also
reports storage 00020001, `Archive (read only)`, under either MTP or PTP. Each
object is a complete `.fma` native envelope: metadata, compressed/raw payload and
footer. Its serial, owner ID and original name form a unique export name. Native
file bytes are not presented as converted editor text in this initial volume.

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

This is a virtual snapshot volume: its capacity is the sum of exposed envelope
sizes, its free writable space is zero, and objects/storage report read-only
access. It is omitted when no public live records exist. The on-device I:space
screen remains the place for physical shared-flash availability. Upload and
delete requests never mutate this volume, even while the RAM volume is writable.

Read-only discovery does not require an installed bootstrap or spare scratch
sectors. Existing envelopes can be exported after the recovery hook disappears,
provided the native chain and firmware layout are valid. That fallback grants
no provisioning/writing authority: its store is explicitly read-only, and the
append/delete, journal and compaction entry points reject it. USB connection
never offers or installs recovery automatically. Writable archive operations
continue to require the explicit on-device setup and ownership checks.

[unpack-archive.py](../../applets/FileManager/tools/unpack-archive.py) uses only Python's standard library
to verify a downloaded envelope and produce native `.raw` bytes plus a JSON
metadata sidecar. It handles both payload layouts and raw/canonical Huffman,
including checksums, dictionary/padding bounds and native metadata. It never
overwrites existing outputs. These native bytes include saved editor/gap data;
they are not an AlphaWord/BetaWriter text conversion. Password metadata is not
encryption. Initial archive USB access is export-only; importing `.fma` records
and bulk restore remain later features.

## Qualification

`tests/check-usb.py` tests both packet sizes, personalities and access modes,
exact exports, filters, protected/deleted/damaged records, forged handles,
1000-handle cursor traversal, cross-storage parents, checksum errors and stale
state reset. `tests/archive/check.py` includes independent unpack goldens,
malformed inputs and read-only store write refusal.

Both native USB suites install independent archive wire fixtures in disposable
NOR without a bootstrap. They exercise both layouts/codecs over real emulated
controllers, retain native file-transfer/callback/IRQ tests, account separately
for disabled archive records and removed applets, and compare the entire NOR
image after exit. Native archives require no extra applet slots. The tests pin
the image bytes for all cases so a later workspace rebuild cannot silently
change the tested applet.
