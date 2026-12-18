# File Manager

Prototype SmartApplet `0xA1F1`. Build with `make -C applets/FileManager` from
the BetaWise root. The default build creates two images. Choose one for
the device. They share an applet ID and cannot coexist.

| Make target in this directory | Image | USB controllers |
| --- | --- | --- |
| `as3000` | `build/as3000/FileManager-AS3000.OS3KApp` | PDIUSBD11 |
| `neo` | `build/neo/FileManager-Neo.OS3KApp` | ISP1161 and ISP1763 |

The family builds select the SmallROM bootstrap and flash bus width at
compile time. Both retain Intel and AMD flash discovery. The Neo image
sets the native Neo-required flag. File Manager checks the hardware level
on entry because an AS3000 applet can also be installed on Neo.
Dwn4 reconstructs the embedded recovery worker (at most 7,168 bytes) from
up to two parts. The enclosing applet can exceed one erase sector.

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

The [Archive volume](../../research/flash-b3/archive-usb.md) accepts desktop
`.gz` files directly in read/write mode when shared flash is available and
Applets mode is off. Give each upload a unique printable ASCII name up to
39 characters. Downloading returns the original gzip bytes. Deleting a gzip
file marks its space for compaction. Native backups stay read-only over USB.
The volume excludes protected and deleted records. Each
`.fma` contains a complete backup with its native metadata. To extract the
native bytes and a JSON sidecar from the repository root, run

```sh
python3 applets/FileManager/tools/unpack-archive.py backup.fma --directory recovered
```

### Installing applets

Press **A** on the USB screen, review the warning and complete recovery setup.
After each restart, press **A** again to authorize the next transfer.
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

**Experimental, emulator tests only.** Recovery setup permanently modifies
SmallROM and reserves one scratch sector. An interrupted
hook update may prevent normal boot. Opening File Manager does not install
the hook. Ordinary archive writes need no hook. The first compaction or USB
applet installation prompts for permanent setup. Vendor Manager erase or compaction can destroy backups and the
workspace. Do not turn off the device or remove batteries during writes.
The AS3000 button can cut power even with interrupts masked.

During compaction, applet activation and their automatic recovery, the RAM
worker displays a warning and a progress bar. The bar tracks verified data
and cleanup. It can pause during a search or an erase and starts over on
restart. Leave power on until the device finishes restarting.

Use fully charged batteries. The prompt shows the ROM's estimated remaining
capacity. The power check requires a valid measurement of at least 3,700 mV.
The percentage at that voltage depends on the battery chemistry and firmware.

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

Each record stores a contiguous payload after the 136-byte header.
File Manager uses DEFLATE with a 1 KiB LZ77 window when it reduces
the complete record size. It measures the encoded data from the RAM file
before writing flash.

To import text, gzip a UTF-8 file on the computer and copy it to Archive.
Select the gzip entry and press Enter to create an unbound AlphaWord file
(BetaWriter if AlphaWord is absent). Restore strips `.gz` and any preceding
`.txt` or `.md`, then uses up to 15 characters. An existing RAM name blocks
restore. The expanded text must fit in file RAM and use characters the
editor can represent. Larger books and binary files can still be stored and
downloaded. Upload checks the gzip signature and stored bytes. Restore
checks each compressed member and converts the text.

When a backup or USB flash upload runs out of room, File Manager offers
[compaction](../../research/flash-b3/compaction-publication.md) only if the
requested record or applet will fit afterwards. Press Esc to leave USB
before reviewing the offer. If there is still too little space, delete
unneeded archives first.
Compaction preserves current files and live backups. When the active
catalog matches and no executable moves, a warm restart keeps file
bindings, saved extents and the ordinary text clipboard. Otherwise the
warning explains that applets restart and the ROM clears undo and the
clipboard. Retry the original operation after restart.

If an earlier compaction or installation stopped before committing its
recovery record, press **C**. File Manager can reuse a compatible record
directly. Otherwise it repairs the record and continues compaction in
the same operation. If power loss interrupts the handoff, press **C**
again to retry. If only a stale record remains, confirm **Repair recovery
record?** to clear it in place.
An abandoned installation stays inactive. Upload it again after compaction.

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
python3 applets/FileManager/tests/archive/check-gzip.py
python3 applets/FileManager/tests/archive/run.py --compressed
python3 applets/FileManager/tests/compaction/run.py --all-cuts
python3 applets/FileManager/tests/installer/check-slots.py
python3 applets/FileManager/tests/recovery-display/run.py
```
