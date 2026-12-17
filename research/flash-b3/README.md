# FileManager flash research

Start with the [implementation plan](implementation-plan.md) for the current
archive format, recovery contract and validation status. FileManager uses a
[private RAM worker](../../applets/FileManager/tests/flash-engine/README.md)
for Intel and AMD command sets. Physical flash programming remains unqualified.

The [backup policy analysis](archive-format-and-backup-policy.md) compares
record identifiers, USB streaming, snapshots and deltas. The earlier
[layout analysis](layout-and-compaction.md) explains sector alignment and
workspace costs.

FileManager writes flash for recovery setup and archive operations.
See [FileManager](../../applets/FileManager/README.md) for controls and limits.
The [archive format](archive-record-v0.md) defines the on-flash records.
The earlier [scanner experiments](archive-envelopes-and-scanner-gate.md)
test removed applets and footer repair. The [warm-start trace](startup-header-reads/README.md)
shows when firmware consults cached applet addresses.

The [codec comparison](compression/on-device.md) measures workspace,
encoded size and native 68000 speed for RLE, LZSS and Huffman coding.

## Hardware and firmware investigations

See [archive options, geometry, endurance and latency](archive-options.md) for
the design report and datasheet references. The Intel-only probe keeps its
experimental driver here in `Flash.h`, `Flash.c` and `FlashWorker.S`. It uses
the standard SDK linker script and CRT. File Manager uses its own flash engine.

The [firmware boundary investigation](firmware-boundary.md) traces normal
Manager allocation, reporting, scanning and erase-all, distinguishes RAM
allocator addresses from flash limits, and records an executed two-constant
admission/reporting experiment for a 256-KiB tail reservation.

The [battery-power and layout investigation](power-and-layout.md) records the
chip's voltage requirements, original serial-update documentation, the executed
3.5-V serial-updater admission test, front-loaded/oversized image options,
journal/fringe uses and the missing neotools migration workflow.

The [shutdown and interrupt investigation](shutdown-and-interrupts.md) checks
watchdog startup and automatic-off paths in all three available ROM versions.
The user's AS3000 test was interrupted by On/Off despite masked interrupts;
the reported connector wiring confirms a separate power-circuit input.
Neo behavior and a GPIO override remain unqualified. The emulators do not
model the separate board power-switch circuit.
The [power-key diagnostic](power-key/README.md) provides a 34-byte DebugTool
RAM routine and an optional applet for non-writing AS3000/Neo hardware tests.

The [NEO space and compression investigation](neo-space-and-compression.md)
identifies the 2013 package's 116-KiB erased-value run, its firmware/trailer
erase-block constraints, and bounded compressed/differential record options.
Read-only package inspection and host sizing scripts reproduce the findings.

## Original Intel B3 probe

The following tests exercise the earlier Intel-only `Flash.c` probe.
Its `FlashOpen` guard returns `FLASH_NO_STORAGE` in normal builds.
This guard applies only to the legacy driver. The probe compiles
`Flash.c` with `FILE_MANAGER_FLASH_PROBE`, authorizing only the model's virtual
`0x410000..0x41FFFF` region. This is not real flash ownership or a reservation.

### Probe validation

```sh
make -C os3k
make -C research/flash-b3
python3 research/flash-b3/run.py /tmp/os3k-flash-b3
```

Use a new output directory. The probe uses private test applet ID `FF03` and is not a
normal applet build target. It is inert unless explicitly armed by a RAM cookie
and then given `p`. **Never install the probe on physical hardware.**

The original AS3000 fixture used a read-only flash mapping. `model.lua` installs scoped byte-command taps as a **CUI fixture**;
actual linked 68000 driver/worker code, firmware startup, applet RAM relocation,
stack, CPU flags and instruction execution remain real emulator behavior.
It supports just the commands used by the probe, not a full flash model.

The original EZ328 fixture assigned `m_csa = data` in `csa_w`, ignoring the
byte-write mask. Native boot leaves `CSA=8080` despite SmallROM's `8007` setup.
The explicit CUI fixtures seed `8007` before opening storage. The stock-MAME
negative case does not seed or emulate anything and correctly refuses the
unsupported mapping. No emulator sources were changed by this work.

Four executed cases:

* Bottom-boot B3 `89:D3`: 257-byte programming using odd source/destination
  addresses, unchanged-byte skipping, 0-to-1 preflight rejection, boundary and
  unaligned erase rejection, full-block erase/verification and reads.
* Top-boot B3 `89:D2`: same workflow with the other identity.
* Unsupported Intel `89:99`: identification/return-to-array only, zero program
  or erase operations.
* Unmodified stock MAME mapping: refusal with zero command writes.

Injected programming cases verify VPP/program-error status propagation (`98`),
a soft-budget overrun that waits for ready and returns `FLASH_WAIT_EXCEEDED`,
and readback corruption that returns `FLASH_VERIFY_ERROR`. The fixture asserts
RAM execution and masked interrupts on every command and non-array read; it
checks return to array mode and restoration of CSA and interrupt mask. It also
checks top/bottom parameter-block geometry. Supported cases issue exactly 260
program operations (257 original + 3 injected) and one erase, preventing an
unchanged rewrite from silently adding programming pulses.

The **272-byte** worker is an ordinary ROM code blob. `FlashRun` copies it into
a two-byte-aligned 512-byte temporary stack buffer for each command operation;
the buffer is reclaimed on return. Volatile byte stores prevent GCC from
discarding the copy as dead data stores when the destination is subsequently
executed through a function pointer. Intra-worker branches are PC-relative and
the blob has no external flash call or relocation. The fixture checks that its
source is in ROM while commands and non-array reads execute from RAM.
There is no custom linker script, CRT-managed RAM worker or RWX RAM image.
The standard QEMU startup/relocation and production ABI checks remain applicable.

These results validate command ordering, guards, RAM placement and software
failure paths **against the fixture**. They do not validate real B3 timing,
retention/endurance, partial-power erase behavior, electrical write timing,
VPP/WP#/reset wiring, interrupt/NMI/watchdog safety, hardware USB, or successful
programming/persistence on a physical AS3000. The driver rejects NEO rather
than extrapolating the AS3000 chip/layout to it.

## Device geometry and recovery

The [updater chip geometry cross-check](updater-chip-geometries.md) verifies
all supplied updater families and distinguishes Micron B3 128-KiB main blocks
from Intel B3 64-KiB main blocks.

[Native service candidates](native-services.md) records the existing AS3000
RAM-copy wrappers and their supported chip dispatch, with remaining qualification
requirements before reuse.

[Recovery-hook cold-boot tests](recovery-hook/README.md) distinguish the rejected
NEO13 hardware-path candidate from executed SmallROM and legacy normal-ROM
trampolines, and document permanent recovery-capsule requirements.

The [single-sector bootstrap](bootstrap/README.md) tests interrupted
restores and access to the vendor updater. The [native wrapper
tests](../../applets/FileManager/tests/native-flash/README.md) and
[call traces](native-callers.md) explain the firmware interfaces and
their limitations. These earlier experiments use disposable MAME images.

[Self-contained SmallROM placement](smallrom-recovery.md) records bit-clear
candidate targets for all three available SmallROM images and
[blank tails observed on two units](smallrom-recovery.md#physical-blank-tail-observations-2026-12-14).
The [layout and update audit](archive-layout-alternatives.md) checks which
firmware segments overlap those ranges and explains the limits of that check.

[Bus width and USB repair boundaries](usb-repair-and-width.md) distinguishes
byte/word part capabilities, firmware-mediated segment uploads, SmallROM
self-update uncertainty and independent manual-updater entry.

[First-slot installation and scanner checks](first-slot-installation.md) corrects
the AS3000 start offset, sizes the protected extent by chip geometry, and records
native validation rules and host-tool placement/upgrade limitations.

## Native caller discovery and physical chip check

The [syscall/boot caller audit](native-callers.md) traces private program and
erase/query services from identified public entries and boot callers on all
three original ROMs. The [cached chip reader](chip-info/README.md) supplies an
eight-byte Neo13 DebugTool routine that reads existing RAM identification data,
with a source build and disposable CPU test. Neither follow-up invokes a native
flash-writing service or qualifies a production backend.

## Dwn4 recovery and platform selection

The [acceptance suite](../../applets/FileManager/tests/recovery/README.md)
exercises downward compaction in applet order with one scratch sector.
File Manager can move with the other applets. Its 208 erased bytes at
offset 256 contain a complete 128-aligned 80-byte descriptor even at
the worst alignment. The worker begins at 464. Publication writes and
verifies the first 78 bytes before committing one bus unit. An incomplete
compatible prefix can be retried. The applet refuses incompatible bits.

A fixed first applet would require a separate placement transaction.
The earlier 22-byte scheme relied on header padding and tied the loader
to a worker build. Dwn4 instead records the worker pieces and CRCs, so
SmallROM can reconstruct the worker from original, packed or scratch
locations. The RAM worker checks candidate layouts before resuming.
The first 34 bytes on AS3000 or 58 bytes on Neo save registers and select
one of three or five slots respectively, including the initial version.
The loader uses PC-relative references. It verifies the installed bounds
before scanning. The installation and recovery tests distinguish a torn
initial vendor hook from an interrupted compaction.

See [Neo boot selection](../../applets/FileManager/tests/installer/README.md)
for both 2 MiB pairings. The older bounds experiment incorrectly combined
the newer SmallROM with the legacy RAM limit. Production discovery rejects
that ambiguous input. No ROM version table is needed.

For additional private checks, run these from the BetaWise root.

```sh
python3 applets/FileManager/tests/installer/check-discovery.py --all-roms
python3 research/flash-b3/check-sc-compat.py
```

The SC 3.8 package repeats the final kilobyte at 5FFC00. Its first 1,012
bytes match the copy at 44FC00. The supplied SmallROM references the
external identity, validator, warm entry and version reply. Moving just
the warm entry fails validation without the trailer. A QEMU test checks
this and a redirected validator against an inaccessible trailer. The
production code leaves the segment alone. The 4 MiB discovery fixture
rejects the external hook inside its applet interval.
