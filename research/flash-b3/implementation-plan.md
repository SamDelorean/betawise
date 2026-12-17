# FileManager archive implementation plan

## Format decision

Each private ID identifies a record kind. Multiple records can share an ID.

| ID | Kind |
| --- | --- |
| `F100` | File version |
| `F101` | Snapshot manifest (reserved) |
| `F102` | Persistent settings (reserved) |
| `F103` | Delta (reserved) |

The format, compression method and payload layout have separate bytes.
The FileManager release can change without changing the record format.
Version zero uses codec 0 for raw bytes and codec 1 for DEFLATE.
The native removed flag keeps every archive out of the applet
directory. A separate state byte marks deleted versions.

## Implementation order

1. [Flash workers](../../applets/FileManager/tests/flash-engine/README.md).
   Run Intel and AMD flash commands from the stack and restore read-array mode
   before returning to firmware.
2. [Recovery](recovery-contract.md). Verify the descriptor and scratch sector
   before replaying interrupted copies. Repair the cached catalog before INIT.
3. [Bootstrap setup](bootstrap-installer.md). Locate the native handoff,
   verify reserved sectors and publish the hook last. A torn activation can
   require vendor service.
4. [Archive records](archive-record-v0.md). Keep file versions separate from
   RAM files. Verify the destination before removing a source.
5. [Contiguous payload](archive-record-v0.md#contiguous-layout-and-deflate).
   Keep all stored bytes after the native header.
6. [Compression](archive-record-v0.md#contiguous-layout-and-deflate). Use
   DEFLATE with a 1 KiB LZ77 window when it saves space after alignment.
   Otherwise store the original bytes.
7. [Compaction](compaction-publication.md). Reclaim removed applets, deleted
   versions and interrupted appends. Confirm before restarting applets.
   Current files survive, undo and clipboard data do not.
8. [Archive transfers](archive-usb.md). Export public native backups as
   read-only objects. Stream gzip files directly to and from shared flash.
9. [Applet installation](applet-installation.md). Require on-device consent.
   Stream to blank flash, verify the image and publish activation before
   restarting.

## Limits

Validation uses disposable AS3000 and Neo MAME sessions. Physical programming
and electrical behavior remain unqualified. The AS3000 power button can
interrupt writes. Vendor erase and compaction can destroy private records.

Future snapshots could reference individual file and settings records.
Keep applet A5 memory out of snapshots. Reuse unchanged versions before
introducing dependencies between incremental backups.
