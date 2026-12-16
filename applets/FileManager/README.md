# File Manager

Prototype SmartApplet `0xA1F1`. Build with `make -C applets/FileManager` from
the BetaWise root. The recursive applet build discovers this directory.

**Neo interface: requires System 3.7 or later; tested on US 3.15.** Its lists
use the built-in small-font service. AS3000 support targets System 3.01. Neo
USB transfer has a separate, stricter ROM/controller qualification; see
[USB support](USB.md).

Choose an installed applet with Up/Down and Enter. Its existing file table
appears as a folder. Up/Down selects a file; R renames, M moves, D deletes,
and Escape returns to the applet chooser. Home/End jumps to the first/last
entry. Neo uses its built-in proportional small font, five visible list rows
and an inverted selection; no installed font applet is required. Names are
limited to 15 bytes.
The file view shows the ID, four-digit hexadecimal tag, and logical byte size.
Delete and move require confirmation. Mutations use the native password prompt
when file password protection is enabled.

## USB transfer

File Manager starts in MTP mode. Connect the cable after opening the applet.
Press **P** for PTP, **M** for MTP, **R** for read-only, **W** to allow writes,
or **X** to show read-only native exports. Reconnect after changing modes.
Finish transfers and unplug before pressing **Esc** to browse locally.
**U** returns to USB. See [USB support and tests](USB.md).

The **AlphaSmart Files** volume converts AlphaWord and BetaWriter documents to and from
UTF-8 text or Markdown. **Replacing a RAM file deletes the old copy when
reception starts.** An interrupted upload can leave an empty file.

The [read-only Archive volume](../../research/flash-b3/archive-usb.md) appears
when public backups exist. It excludes protected and deleted records. Each
`.fma` contains a complete backup with its native metadata. To extract the
native bytes and a JSON sidecar from the repository root, run

```sh
python3 applets/FileManager/tools/unpack-archive.py backup.fma --directory recovered
```

### Installing applets

Press **A** on the USB screen, review the warning and complete recovery setup.
Reconnect and copy one compatible `.OS3KApp` to **Applets**. The volume also
supports readback. Uploads stream into flash and activate after verification.
Activation restarts applets, keeps current files and clears undo and clipboard
data. A verified upload can release undo data even if activation then fails.

An interrupted upload stays hidden. If space runs out, leave USB, confirm
cleanup and retry from the host. Images requesting initial file allocations
and individual applet deletion are unsupported. Self-upgrades require the
FileManager compatibility marker. See the [installation contract](../../research/flash-b3/applet-installation.md)
and [native tests](tests/applet-install/README.md).

## Space and backups

**I** shows free and total file RAM and applet flash, plus archive status.
RAM includes reclaimable allocation slack. Deleted images still occupy flash.
Unknown capacities show a question mark. See [applet discovery](../../research/flash-b3/applet-walk.md).

**Experimental, tested only in MAME.** Recovery setup permanently modifies
SmallROM and reserves two journal banks and a scratch sector. An interrupted
hook update may prevent normal boot. Opening File Manager does not install
the hook. Vendor Manager erase or compaction can destroy backups and the
workspace. Do not turn off the device or remove batteries during writes.
The AS3000 button can cut power even with interrupts masked.

| View | Key | Action |
| --- | --- | --- |
| RAM files | B | Back up the selected file and retain the RAM copy |
| RAM files | A | Archive the file and remove it from RAM after verification |
| Local browser | V | Show archived versions across applets |
| Archive | Left / Right | Change page (up to 250 entries per page) |
| Archive | Enter | Restore a RAM copy |
| Archive | R | Restore and remove the archive after verification |
| Archive | D | Mark a version deleted without immediately reclaiming flash |
| Local browser | C | Reclaim deleted records and interrupted uploads |

Restoring over a matching name asks before deleting the RAM copy. If restore
fails, the backup remains available. New editor files do not take over File
keys. Backups retain native metadata and passwords. Passwords do not encrypt
the data. See the [archive format](../../research/flash-b3/archive-record-v0.md).

New records use up to 20 spare header bytes. Older contiguous records remain readable.
File Manager uses Huffman compression only when it reduces the complete record size.

When a backup runs out of space, File Manager offers [compaction](../../research/flash-b3/compaction-publication.md).
Confirming restarts applets and preserves current files and live backups.
Undo history and clipboard data are lost. File Manager checks the original
file before resuming a pending backup. Declining cancels the operation.

## Implementation and tests

Folders are applet-owned tables. The native 16-bit tag can identify a File
key or another applet-specific record. A move transfers native bytes without
conversion. See [native file tables and moves](FileTables.md),
[menu implementation history](MenuHistory.md), the
[file manager investigation](../../research/file-manager/README.md),
[flash discovery and setup](../../research/flash-b3/bootstrap-installer.md)
and [recovery tests](tests/recovery/README.md).

Run these checks from the BetaWise root with the pinned toolchain. The
native tests need the private firmware fixtures and workspace MAME.

```sh
python3 applets/FileManager/tests/archive/check.py
python3 applets/FileManager/tests/archive/run.py
python3 applets/FileManager/tests/archive/check-ui.py
python3 applets/FileManager/tests/archive/run.py --compressed
python3 applets/FileManager/tests/compaction/run.py --all-cuts
python3 applets/FileManager/tests/journal/run.py
python3 applets/FileManager/tests/recovery-display/run.py
```
