# FileManager USB object transfer

`Usb.c` owns EP0 and the AS3000 PDIUSBD11 backend; `UsbNeo.c` owns the
Neo ISP1763 backend and uses [Usb1161.h](Usb1161.h) for early boards. `Mtp.c` handles object
transactions; `UsbFiles.c` reads native metadata; `UsbText.c` adapts the ROM
text scanner and plain-text mapping to UTF-8. The **AlphaSmart Files**
volume uses ordinary applet RAM and the standard SDK linker and CRT.
The device exposes objects over USB without mounting a block device.

## Additional volumes

The [Archive volume](../../research/flash-b3/archive-usb.md) exports complete
public backups as read-only `.fma` objects. Protected and deleted entries
are hidden. Read/write sessions also support direct `.gz` uploads and
deletions when flash ownership checks pass and Applets mode is off.
Recovery setup is unnecessary for ordinary appends. Free space accounts
for the next envelope and reserved scratch sector. A partial upload can
require compaction before another append.

Press **A** on the USB screen to enable or disable **Applets**. Review
the warning and reconnect. In write mode an upload streams to flash.
Activation restarts applets and clears undo and clipboard data. The host
must retry after cleanup if space ran out. See [installation and recovery](../../research/flash-b3/applet-installation.md).

## Using it

1. Open File Manager, then connect USB. Supported hardware automatically starts
   MTP read/write mode; no U/menu confirmation is required.
2. Press **P** for PTP, **M** for MTP, **R** for read-only, or **W** for
   write/delete access.
3. Press **X** to toggle advanced native `.raw` exports. They are off by default
   and remain read-only even in a write-enabled session. The screen shows the
   current setting. It lasts in applet RAM, not persistent flash settings.
4. Changing mode/access/raw visibility ends the old session. Reconnect if
   already attached so the host rediscovers descriptors and object handles.
5. Finish host operations, unplug, then press **Esc** for local file browsing.
   USB is paused while browsing; **U** resumes the default MTP mode.

Controller ownership starts synchronously on focus, before the ROM outer event
loop can enter its keyboard/Manager USB workflow. This does not switch into
FileManager from inside an already-running stock keyboard USB loop.
Unsupported hardware retains local browsing rather than showing a modal error
on every focus.

The private SDK helpers in [os3k_rom_internal.h](../../os3k/os3k_rom_internal.h)
expose checked dispatcher, entry point and file-global discovery.
The applet follows CPU vector 10 at 0x28, validates the A-line dispatcher
and reads the table address from its LEA. It checks the directory returned
by AppletFindById (143), the two folder operands and record stride in
FileFindByTag (126), and the clipboard operand in FileGetFreeSpace (107).
The file initializer, heap accounting and applet validator must agree.
The clipboard slot points to a native file record. USB excludes that
record and its reserved ID. Recovery checks the record and clears its
stale mirror pointers when restarting applets. FileBindState returns
a backing buffer and overwrites the four bindings, including when the
caller passes null pointers. It cannot safely stand in for this lookup.
Only the test harness uses firmware hashes to identify its inputs.

Controller takeover also requires agreement between the IRQ5 wrapper and
the slot computed by the native interrupt registration routine. Neo needs
the stock callback's dual-backend dispatch and a matching controller ID.
Selector 2 uses ISP1161 with bulk OUT 1, bulk IN 2 and interrupt IN 3.
The other path checks for ISP1763 and retains bulk OUT/IN 1 and interrupt
IN 2. Both use the same FileManager binary.

Run `python3 tests/installer/check-discovery.py --all-roms` from this
directory with the private ABI inventory and intermediate Manager packages.
The following are structural results. Only AS3000 3.01 and Neo 3.15 with
ISP1161 or ISP1763 have native USB transfer tests.

| System | Native tables | USB backend | Archive and recovery discovery |
| --- | --- | --- | --- |
| AS3000 3.01 | Pass | PDIUSBD11 | Pass |
| Neo 3.01 and 3.2 US | Pass | Unavailable | Pass |
| Neo 3.4 and 3.7 US | Pass | Unavailable | Pass |
| Neo 3.8 SC | Pass | Unavailable | Refused |
| Neo 3.15 US | Pass | ISP1161 or ISP1763 | Pass |

The SC package from the Finnish installer boots through 5FFF98 in its
third segment. That address lies inside the 4 MiB applet range. The
supplied SmallROM on 2 MiB hardware ends the range at 5F0000 instead.
SmallROM uses the compatibility block before reaching the boot hook.
The external entry is accepted only on 2 MiB layouts with a matching
internal entry and a protected last sector. See the [2005 SmallROM
checks](../../research/flash-b3/mixed-neo.md) for the verified US 3.15 case.
Recognition of native structures alone does not qualify UI services,
physical flash or an arbitrary firmware revision. See the
[Neo integration notes](../../research/usb/file-manager-neo.md).
Physical USB acceptance remains unfinished.

## Text objects

Applet-named folders contain file objects. AlphaWord/production BetaWriter
owner ID **A000**, and development BetaWriter **FF60**, receive converted text
views. Owner identification is by header ID, not a guessed filename.
Other applets keep their existing logical-byte objects.

Downloads use `TEXT_EDITOR_READ_ONLY | TEXT_EDITOR_DEFER_LAYOUT` with native
`TextEditorInit`, followed by `TextScanInit(TEXT_POSITION_START)` and plain
`TextScanRead`. This skips interactive editor layout initialization while
retaining read-only file resolution. It uses the
same ROM scanner used by the writers' text-transfer paths. Formatting controls,
internal gaps and opaque history records are omitted. Hidden regions are
excluded; visible protected regions remain visible, matching native Send.
Export does not initialize an editable editor or rewrite source bytes.

The [BetaWise encoding helpers](../../os3k/os3k_encoding.h) handle UTF-8
and Windows-1252. File Manager handles BOM removal, newlines and editor
control bytes. Host text is UTF-8 with LF newlines. The writer's Windows-1252 characters,
including accents and smart punctuation, are mapped explicitly. CR, LF and CRLF
source endings normalize to LF. Undefined native character slots, malformed
record framing, native forms and files that cannot be opened by the native
read-only scanner do not get a converted view; their raw view is available
when enabled. Password-bearing records stay excluded from both views.

A streaming content heuristic selects `.md` for headings, repeated emphasis
markers (`**`, `***`, `__`, `___`), fences, block quotes and bullet prefixes;
otherwise it selects `.txt`. It handles delimiters split across scan buffers.
It is not a full Markdown parser and can classify literal repeated punctuation
as Markdown. No source text is rewritten to add/remove Markdown syntax.
A recognized existing `.txt`/`.md` suffix is replaced rather than doubled.

Both `.txt` and `.md` uploads to writer folders accept UTF-8, with an optional
initial BOM. Characters map to Windows-1252 and CR/LF pairs normalize to native
CR. Invalid UTF-8, embedded controls/NUL and unrepresentable characters fail the
transfer. Native control-marker characters (Windows-1252 A1–BF except degree
B0), including the section sign, are also rejected: the plain importer does not
preserve them reliably. Bytes are stored as plain native text with flag 04 clear,
following the normal Manager receive model. The receiving writer initializes its native
editor representation when it opens the file. No native editor runs during USB
reception. The ASCII basename is limited to 15 characters; `.txt`/`.md` are host
view suffixes. New documents receive the unbound named-file FFh tag.

## Raw views and mutations

With X enabled, writer documents additionally expose `.raw` aliases containing
exact native logical bytes, including gaps, formatting and history. These
aliases report read-only protection and reject deletion. `.raw` uploads are
rejected: no raw restore is implemented. A raw byte stream alone is not a full
backup of tags, passwords, reservations or editor metadata.

Both personalities support sessions, storage IDs/info, object counts,
handles/info and downloads. Write-enabled sessions add SendObjectInfo,
SendObject and DeleteObject; read-only sessions omit/reject those operations.
Data streams through bounded buffers; there is no whole-file conversion buffer.

RAM uploads need an existing non-System destination, RAM and available native
file/session slots. Leading dots/spaces, trailing spaces and native-invalid
punctuation are rejected. A matching ordinary name is replaced case-insensitively
when reception begins: the original is deleted first. Protected and special
files cannot be replaced. The Files volume does not support rename or folder creation.
A native folder-selection failure cannot fall through into the previous folder.
FileManager's own empty folder is enabled through header flag 40h.

Session handles survive native ID renumbering. Converted and raw aliases of a
deleted file are both invalidated. Raw aliases are always immutable. Ordinary
converted text can be deleted despite native editor flag 04; unresolved special
bits 01/08 still block deletion. Other objects retain the earlier 0Dh guard.

The RAM volume has 256 file handles, including aliases and tombstones; native file
slots are a separate limit. Cancellation, reset, session close and exit discard
only volatile transfer state. An interrupted RAM upload remains an ordinary empty
file; complete uploads have their logical length published at completion.
Completed host deletion is immediate. No concurrent native writer may run during
a session, and the small event queue is not a complete external-change notifier.

## Passwords and ownership

Native per-file passwords contain up to six bytes and have a separate global
protection setting. They are access control, not encryption. USB conservatively
excludes any nonempty stored password, even if global protection is off; there
is no USB unlock interface. Native file flags, region flags and passwords are
distinct. See the [file API](../../os3k/os3k_file.h),
[flag/password research](../../research/syscalls/file/README.md), and
[native text token audit](../../research/syscalls/text/token-semantics.md).
BetaWriter's [text source](../BetaWriter/TextSource.h) and
[editing](../BetaWriter/Editing.c) use the same native byte repertoire.

The exclusive foreground loop polls USB, ScanKeyboard and GetKey(false),
excluding native connection/special-key applet switching. AS3000 keeps its USB CPU
interrupt source masked; Neo uses its owned IRQ5 callback. Other interrupts
remain enabled. The callback, USB mask,
GPIO, folder, idle-sleep and automatic-off settings are restored on exit.
Physical On/Off is not blocked. Restoration does not resume an old host
configuration: unplug before returning to native USB operation.

## Interrupted RAM file transfers

On/Off is not blocked and may bypass KillFocus. Reopen FileManager and reconnect
USB after interruption. The old session and handles are discarded. Transfers
restart from the beginning; no automatic resume is provided.

Upload capacity is reserved in the destination's actual file, but logical length
stays zero until the complete data phase and UTF-8 validation succeed. A failed,
cancelled or interrupted upload remains an ordinary empty file, including when
it replaced an existing document. A final response can be lost after completion,
so inspect the destination before retrying. Empty files are not automatically
removed: they are indistinguishable from legitimate empty documents. Their
reserved RAM may remain occupied until they are deleted or replaced. RAM uploads create no
journal, last-upload record or hidden staging file. Allocation can fail after
an original has been deleted; native filesystem operations are not atomic against
power loss. This is a basic transfer contract, not an old-file backup guarantee.

Neo verifies live callback ownership before restoring registers; fresh ROM or
foreign ownership never receives a stale session's snapshot. Unknown foreign
ownership is refused. AS3000 disconnects using current GPIO and IRQ state.
Ordinary Esc/KillFocus releases the current session. These lifecycle guards are
independent of file publication. See [research and test scope](../../research/usb/interrupted-transfers.md).

## Host compatibility

AS3000 endpoints advertise eight-byte maximum packets; Neo uses 64 bytes.
PTP versus MTP is not a packet-size choice. The minimal MTP personality advertises the Microsoft
extension/compatible-ID descriptor but lacks richer object-property operations;
PTP omits that binding. Both use the same converted-object implementation.

The historical prototype failed with libmtp 1.1.20's eight-byte endpoint
handling; gphoto2 showed partial compatibility. These changes do not establish
normal desktop mounting or software-free operation across Windows/macOS/Linux.
The experimental 081E:BDFD/BDFE identities remain test identities, not newly
assigned USB IDs. See [historical results](../../research/usb/mtp-prototype/README.md),
[USB Still Image specification](https://www.pjrc.com/tmp/usb_still_img10.pdf),
[libgphoto2](https://github.com/gphoto/libgphoto2/tree/master/camlibs/ptp2), and
[libmtp](https://github.com/libmtp/libmtp).

## Reproduction and results

From the Betawise root:

```sh
make -C applets/FileManager -j2
python3 tests/ui/check-small-list.py
python3 applets/FileManager/tests/check-usb.py
FILE_MANAGER_PACKET_SIZE=64 python3 applets/FileManager/tests/check-usb.py
python3 applets/FileManager/tests/check-usb-applet.py
python3 applets/FileManager/tests/check-usb-neo.py
```

The synthetic test compiles the actual responder, native reader and converter
against an independent native-file/scanner peer. It covers both personalities
and access policies; both writer identities; Markdown/UTF-8 boundaries;
formatting/hidden/history removal; zero-length uploads; raw visibility,
protection and alias invalidation; invalid text/framing; duplicate names; and
cancel/delete/renumber behavior. It uses no firmware, network or USB device.

Build both emulator drivers from the workspace `mame` checkout:

```sh
make -C ../mame -j2 SUBTARGET=mame \
  SOURCES=src/mame/skeleton/alphasneo.cpp,src/mame/skeleton/alphasma3k.cpp
```

The native test requires workspace `mame/mame` and reviewed AS3000 ROMs in
mame/roms (override ROM location with `--roms`). Disposable flash contains FileManager plus
a separate text-owner fixture with A000 or FF60 identity. It exercises actual
ROM file allocation, scanner and plain-text mapping, UTF-8 text round trips, named-file tags,
empty/invalid/cancelled uploads, raw aliases and deletion rejection. An explicit
owned encoded fixture includes a 512-byte gap, style/hidden markers and an
opaque history record; text export strips these while raw bytes stay identical.
It also checks automatic MTP entry, PTP/access/X switching, descriptors, generic
binary transfer, Esc return and USB IRQ-mask restoration. This is not a replay
of the complete AlphaWord/BetaWriter UI or a physical USB/desktop-client test.

Exact AS3000 controller DDRAM predicates and CPU/RAM assertions are the oracle;
no screenshots/model inference or saved user session is used. Localhost socket
permission is required, not VHCI/root. Generated RAM/flash/logs are disposable
and deleted by default.

The Neo runner installs FileManager with inert folder fixtures and no font
applet. Its lists and USB status screen use the built-in nine-pixel small
font. It covers 64-byte descriptors, odd/full/short bulk boundaries and ZLPs, interrupt events, EP0 stall recovery, native binary/plain-text
round trips, invalid/empty/cancelled uploads, and raw isolation. CPU assertions
cover reacquisition, the compiled KillFocus handler and foreign-callback
rejection. ISP1763 also exercises IRQ5 dispatch with foreign foreground A5
and Esc while attached. Use `--neo1` for PF6 polling and unplug before Esc
on ISP1161. Leaving VBUS high can return control to the stock USB loop.
Screens use exact whole-screen bitmap comparison with three identical
controller samples,
normal cursor hide/restore calls and preserved guest registers/scratch RAM.
See [reproduction and controller notes](../../research/usb/file-manager-neo.md).

2026-12-06: build, eight- and 64-byte synthetic suites, the independent Neo
controller contract test, all three AS3000 native cases and Neo FF60 MTP
read/write, A000 PTP read/write and FF60 PTP read-only passed. Physical devices
and desktop-client acceptance remain outside these results.

Native-list follow-up: all Neo cases also verify seven-row list scrolling,
Home/End selection and populated/empty file folders using the pinned ROM's
proportional font. References are generated from explicit expected labels and
independent geometry, never from captures. The SDK helper contract test covers
on-demand labels and optional immediate widget drawing without retained tables.
