# Bindings across native Manager transactions

Checked 2026-12-16. Original Neo System 3.15 executes in disposable MAME
flash/RAM through the packet adapter in [run.py](run.py). This exercises native
Manager handlers with neotools requests. It does not execute Windows Manager,
physical USB delivery, other ROM versions, or physical hardware.

Reproduce from the workspace root:

```sh
python3 betawise/research/memory-allocation/manager/check-bindings.py
```

Requires the original private Neo packages, local MAME, neotools dependencies
and the m68k Linux assembler used by the existing fixture. The current emulator
accepts native byte program commands. This test disables the older fixture's
command-lane normalization and adds `-noreadconfig`. Temporary inputs and
captures are automatically discarded.

The supplement permits an empty applet folder, creates an ordinary native file,
and calls native FileBindState for that file and the clipboard. All eight
outputs point into the second fixture applet's actual A5 allocation. The tiny
callbacks do not rebind, clear file records or perform file operations.
Existing checks still verify native finalization, A5 bases, executed INIT,
readback and removal. Replacement uses neotools' force operation, which removes
the existing ID and installs it again. It is not proof of every Windows Manager
upgrade sequence.

Ordinary-file bindings remain 7C840/7C844/7C848/7C84C and clipboard bindings
remain 7C850/7C854/7C858/7C85C after an ordinary warm restart, install
finalization, install restart and replacement restart. After global INIT,
native startup has also repopulated the old A5 variables through those bindings.
The test asserts both retained addresses and refreshed values. There is no
blanket unbinding in these exercised native transactions.

The older full-zero read observer is inappropriate for this supplement because
native startup can refresh bound variables after clearing A5. Completion instead
requires the valid init marker plus either the native event-loop observer or an
increased counter written by an executed INIT callback. This does not bypass
native installation or inject its registration outcome.

## Can an old A5 address reach the native record array?

The native invariant checker embeds the following first-record and first-data
addresses. These are specific to the original binaries in the ABI inventory.
Its 72-byte records occupy a fixed 128-entry array below file data.

| ROM | Native records, exclusive end | File data begins | A5 top |
| --- | --- | --- | --- |
| AS3000 3.01 | 1042..3442 | 4558 | 3D800 |
| Neo 3.01 | 109A..349A | 69C0 | 7D800 |
| Neo 3.15 | 10D2..34D2 | 1509C | 7D800 |

The checker entries are 4E3ABC, 5E6430 and 43C832 respectively. Each loads its
first record, first data address and current file/A5 boundary. Applet A5 grows
downward from its top and is admitted above the system/file-data start. A valid
old A5 address therefore cannot directly point into the fixed native records.
It can become another applet's storage or file-buffer space after RAM is
reassigned. A binding value already corrupted, incorrectly registered or derived
from an out-of-bounds variable could reach low metadata, but that requires an
additional bug. This experiment does not establish the cause of historical
single-bit changes in native file records.

## FileManager protection and remaining scope

[DwnWorker.c](../../../applets/FileManager/DwnWorker.c) clears all four addresses
in the qualified ordinary and clipboard records before its global-init handoff.
The worker walks the native folder tables in RAM. This prevents retained bindings crossing
our transition. Its snapshot before handoff still runs with current A5 valid.

Installing FileManager does not automatically sanitize independent Manager
transactions. A general remedy would need to unbind before every global A5
reinitialization, including vendor-triggered transitions. An arbitrary applet's
INIT can run after native file work or other callbacks, so adding cleanup there
is insufficient as a universal fix. A bootstrap hook or ROM change would need
separate implementation and qualification. Clearing bindings cannot reconstruct
already damaged bytes, and this mitigation does not cover unrelated corruption.

## Broader file-state reset check

The same reproducer now seeds 384 bytes in the ordinary file, shrinks live length
to 256, seeks to 53, assigns a password and tag, leaves it cached open, and sets
128 clipboard bytes in format 1. It asserts metadata and payload at every stage.
The test's own setup calls are native file APIs. Callbacks do no file work.

| State | Before ordinary restart | After ordinary restart | Install finalized and after INIT |
| --- | --- | --- | --- |
| Cached open record | 111A | 0 | 0 |
| Selected applet file context | 1 | FFFFFFFF | FFFFFFFF |
| Folder selected group / file | 0 / 1 | FF / 0 | FF / 0 |
| Ordinary live / saved length | 256 / 384 | 256 / 384 | 256 / 256 |
| Ordinary position | 53 | 53 | 53 |
| Clipboard live / saved length | 128 / 128 | 128 / 128 | 0 / 0 |
| Clipboard format | 1 | 1 | 1 |

Ordinary name, password, flags, tag and the seeded payload remain intact. Native
installation shrinks the ordinary capacity to 512 and leaves its end below the
new A5 boundary. The initially opened last file has much larger capacity, so
this tests releasing surplus rather than starting with already-small buffers.
Replacement produces the same checked state. This demonstrates cache and
selection cleanup, plus installation's clipboard/undo loss. Preserved metadata
and an empty clipboard retaining format 1 do not by themselves establish faults.

Static Neo 3.15 checks agree. The retained-RAM branch at 439DFE resets each
folder's group byte and selected-file word, clears cached open record 34D2 and
calls the native invariant checker. The global INIT loop sets the current
contexts for each callback and calls FileClose after each one, then clears the
contexts. Startup also explicitly clears clipboard format 4 at 4170E4..4170F0.
Other clipboard formats are not unconditionally cleared by that early branch.
The native file record has no other identified applet-supplied pointer fields
besides the four bindings. Its data address is managed by the ROM. Opaque bytes
and unexamined applet-specific saved structures are outside that conclusion.

A stale binding corrupting an unrelated A5 variable could indirectly lead to a
later invalid buffer address or length and subsequently damage low metadata.
That is a possible chain, not a reproduction of the historical corruption.
This audit has not identified an additional installation reset defect.
