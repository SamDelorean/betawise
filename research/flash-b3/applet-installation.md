# Direct applet installation

Initial contract: opt in with A inside FileManager's USB screen, confirm the
restart/direct-flash notice and complete recovery setup if needed. This adds a
flat Applets storage beside RAM and public archives. Reads expose live native
images; writes accept one `.OS3KApp` per restart. System firmware and F1xx
private/archive IDs are excluded. Individual applet deletion is initially
unsupported. The name starts with the native ID so desktop replacement behavior
does not require deleting a protected installed object before an upgrade.

Incoming bytes stream directly to the qualified blank native tail. Only the
136-byte prefix and transport chunk are buffered. Header admission checks image
size/alignment, live flags, ID, callback/resource bounds, header version, applet
slots and additional A5 RAM. The initial writer accepts SDK-style images without
ROM-requested initial files (`fileCount` and `fileUsage` zero); custom applet INIT
code remains responsible for its own file allocations, as under Manager.

An F104 allocation receipt precedes any code byte. Signature bytes stay FF.
Payload/footer and the normalized full image CRC are verified before activation.
Partial uploads stay invisible to the vendor scanner and are reclaimable with
ordinary archive/applet compaction. No native file or staging-sized RAM buffer
is created. Store-full returns promptly to the host; Esc offers on-device
compaction and the user retries the copy after cleanup.

Activation uses the existing journal/capsule, rather than returning through ROM
while an erased code sector might be incomplete. At most three physical sectors
are involved: the new four-byte magic can cross a sector boundary, and an
upgrade additionally changes the old header's high flag byte from FF to FE.
All other sector bytes are copied verbatim through verified scratch. Literal
patch bytes live in protected journal metadata. Catalog repair replaces the
old logical index, preserving native file-folder ownership even when physical
image order changes. New applets append a logical slot.

After a committed activation plan, RAM mutators return busy. The responder can
finish its success response and provide provisional readback with normalized
magic. FileManager waits for the bulk IN FIFO to be consumed, stops USB, then
jumps through its RAM trampoline into the SmallROM bootstrap. Esc/focus loss
must take the same path once the transaction is committed. On/Off interruption
is handled by the installed bootstrap before ordinary startup.

Plan action INSTALL uses owner=new ID, file=the discovered native ID-cache
address, extent=image size, checksum=full image CRC, semantic=the new file-RAM
limit and serial=new header address. Handoff
repairs the catalog and the changed slot's cached ID, flags and file-usage
request. SDK-style images request zero initial file storage. It also updates the
file/A5 boundary; merely changing header pointers leaves a new applet without
allocated A5 and leaves upgrades using the old heap limit. The locator verifies
the native scanner's parallel table stores and startup's heap-limit load in all
three known ROMs. The table layout is derived/qualified, not a version-address
lookup. Handoff clears ordinary and global clipboard mirror bindings, and
selects FileManager temporarily. After full image verification, FileManager closes the file cache and requests
the ROM's global snapshot/compaction operation. The last allocation may own the
entire remaining RAM arena; a free-space query alone does not release that
capacity. The installer then requires genuinely unused tail space below the new
A5 boundary, so the warm startup clear cannot zero retained file bytes. This is
conservative about reservations. A rejection/interruption after this snapshot
may already have discarded undo, as the consent warns; a partial payload has
not reached this step. Normal INIT rebuilds A5, preserving current file bytes
while discarding clipboard working state. On focus FileManager
checks the installed image, restores the prior startup preference and retires
the transaction before reconnecting USB with applet mode retained for this
continuation. FileManager self-upgrades require the private FMI1 compatibility
marker so older releases cannot unknowingly strand an INSTALL transaction.
This marker is compatibility metadata, not code authentication.

Acceptance coverage:

- Actual native append and replacement, including FileManager itself, both
  geometries, changed A5 requests, ordinary files and bound clipboard state.
- Applet payloads larger than available file RAM; constant streaming workspace.
- Slot/RAM/size/header/footer/ID/resource and compatibility refusals, no target
  mutation on rejection, original images preserved until commit.
- Partial headers/bodies, footer and journal publication cuts; target erase,
  target programming, handoff and finalization interruptions.
- Same-sector and cross-sector header patches, preserving all unrelated bytes.
- MTP/PTP opt-in/cancel, readback, direct streaming, busy freeze, success response
  acknowledgement before restart, stale callback/IRQ handling and reconnect.
- SmallROM vendor service remains accessible; no physical-device programming.

Reproduce the firmware-free packet/admission checks with
`python3 applets/FileManager/tests/check-usb.py` and repeat with
`FILE_MANAGER_PACKET_SIZE=64`. These run under `make check`. Native acceptance
commands, disposable inputs and interruption boundaries are documented in
[the installation test instructions](../../applets/FileManager/tests/applet-install/README.md).

The replaceable capsule is 7,018 bytes, within its 8 KiB RAM area with a 1 KiB
worker-stack allowance and 128-byte loader margin. The immutable 1,352-byte
SmallROM loader is unchanged. It checks actual stack separation before copying
or executing a capsule. No new resident worker or linker customization is added
to the SDK or other applets. This remains an emulator-qualified prototype;
physical flash programming and interrupted initial hook activation are not
claimed safe by these tests.
