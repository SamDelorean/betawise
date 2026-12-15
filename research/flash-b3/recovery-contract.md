# FileManager recovery contract

The [MAME tests](../../applets/FileManager/tests/recovery/README.md) exercise
recovery before the firmware reads a potentially damaged applet chain.
The bootstrap handles startup. A replaceable RAM capsule completes the plan.
This prototype leaves installation to a separate step.

## Immutable bootstrap, replaceable recovery

[RecoveryBootstrap.c](../../applets/FileManager/RecoveryBootstrap.c) and
[RecoveryBootstrap.S](../../applets/FileManager/RecoveryBootstrap.S) form a PC-relative SmallROM
bootstrap template. Its checksummed configuration supplies the original vendor
handoff, two journal-bank addresses, bank size, flash/RAM bounds and an optional
emulator observer. There is no firmware-version address table in the template.
Address discovery and programming are not part of this prototype.

The current template occupies 1,352 bytes, including an initially erased
six-byte trampoline hole at offset `0x502`. Code/configuration end before that
hole; its 64-byte CRC table follows the hole. The fixture puts the trampoline at
AS3000 `403F98` or Neo `405F98`, with entry at `403A96` / `405A96` respectively.
Both complete windows lie in the previously checked blank SmallROM tails. The
builder rejects overlap, external helpers, absolute code relocations and writable
globals. This is a raw-blob linker recipe, not a custom applet linker script.

The bootstrap validates a fixed 172-byte big-endian boot envelope and a capsule
CRC, copies the independently linked capsule into reserved hardware-stack RAM,
checks its RAM copy, then calls it. Detailed plan validation remains in the
replaceable capsule. New plan formats can therefore change without modifying
the immutable code, provided they retain the boot-envelope and completion
contract. Boot-envelope version and inner plan version are separate.

A fixed arbitrary RAM address is unsafe: a legitimate file can occupy it. The
prototype uses `RAM end - 8192` for its capsule and checks at least 1,024 bytes
between the capsule's end and its current stack frame before copying. The
build checks capsule size and linked compiler stack frames.
Its largest nested path remains below the clearance budget. Neither capsule nor
worker requires permanent A5 RAM. Files of 128 KiB spanning the old `20000` RAM
location are included in the native tests. Future larger capsules must satisfy
the same clearance check; passing a flash CRC is not permission to overwrite RAM.

## Persistent plan and ordering

[Recovery.h](../../applets/FileManager/Recovery.h) defines all persistent fields as 32-bit target-endian values. The
current inner header is 216 bytes, followed by sector steps, source fragments,
catalog entries and any immutable literal data. The capsule follows that plan.
The boot envelope covers its own bounds, geometry/profile, generation and capsule
description. The separate plan CRC covers the remaining immutable metadata too.
Commit, completion/handoff and per-step progress fields are excluded from CRCs.
Unknown versions and unsafe bounds fail before a target is erased.

Each step creates an entire desired sector in a full-sector scratch block:

1. Erase scratch, copy the specified source fragments in bounded RAM chunks,
   leave unmentioned bytes erased, and verify the desired sector CRC.
2. Program/verify `prepared = 0`. Only then may the target be erased.
3. Erase/program/verify the target. An already matching target needs no erase.
4. Program/verify `applied = 0`. Only then may the next step reuse scratch.

A partial progress word is not a committed marker. An incomplete target is
reconstructed from verified scratch, rather than assuming interrupted erase
produced only clean `FF` bytes. A completed target with a torn completion marker
is recognized by CRC and avoids an unnecessary erase. Whole-request validation
rejects a plan that would destroy any later source or reuse a destination sector.
The mixed 96/128 KiB AS3000 geometry is exercised explicitly.

Two journal banks alternate. Publish immutable metadata and the capsule, verify
them, then write `COMT` last. Never publish a successor while its predecessor is
pending. The 32-bit generation selects the newer committed bank, including wrap;
ambiguous ordering fails closed. Torn uncommitted successors are ignored.

After every target is applied, `done` becomes zero. Successful RAM handoff clears
one bit of `handoff`, producing `7FFFFFFF` (acknowledged). Before preparing/erasing
its inactive peer, the completed bank clears one more bit, producing `3FFFFFFF`
(retiring peer). That durable receipt distinguishes a torn inactive-bank erase
from unexplained corruption of a committed active bank. An old commit word may
survive part of an erase; CRC failure alone must not strand a safe rollover.
Without the receipt, committed-header corruption fails closed. The normal caller
must use the retirement operation before erasing the inactive bank.

The prototype reserves two journal sectors plus one full scratch sector. This
is a conservative qualification layout, not a claim of negligible overhead:
with 128 KiB sectors it consumes 384 KiB. Final provisioning must report this
cost and refuse to overlap firmware, existing applets or archive data. Fixed
workspace addresses must remain reserved while the immutable configuration
refers to them. Third-party installers do not automatically honor this policy.

## Returning to ordinary firmware

Complete the entire copy plan before handing control back. This keeps recovery
independent of whether FileManager itself is temporarily incomplete. The capsule
contains no main-ROM, syscall, A5 or UI dependency.

Clearing only the applet-init marker does **not** rescan the cached applet
directory on the retained-RAM warm path. The capsule therefore verifies every
planned live catalog entry against the reconstructed ROM, replaces the complete
ordinary directory while preserving System, clears only applet-init/progress,
and restores the previous startup ID. Then it acknowledges handoff in flash.
Normal firmware INIT clears/rebuilds A5 and ROM-valued pointers. Full-init magic
and file RAM are preserved. A power interruption before acknowledgement repeats
this repair; an acknowledged transaction does not repeatedly initialize applets.

If RAM is already lost, do not invent retained catalog/file state: finish flash
recovery and let ordinary cold initialization run. MAME's fresh-SRAM initializer
currently supplies the reset-vector alias that its board model needs. The lost-
RAM test removes disposable SRAM NVRAM so that initializer runs; writing zeroes
over the emulated reset vectors tests an unrelated missing boot-alias behavior.

Invalid committed metadata/capsules stop in the bootstrap without entering the
vendor updater automatically. The explicit native service-key/password path
precedes the hook and remains available. This avoids invoking the updater's RAM
workspace as an automatic response to a recoverable application transaction.

## Qualification and limits

`applets/FileManager/tests/recovery` contains firmware-free CRC/wire/blob/stack
checks; direct native flash execution; real SmallROM restart tests with a native
128 KiB file; and native vendor-service/USB tests. The restart matrix checks
complete NOR images, scratch reuse, both boot geometries, durable-boundary cuts,
partial marker/erase/program states, successor publication, generation wrap,
retirement, malformed data, directory repair, A5 clearing and prior startup.
Cold-RAM recovery is separate from retained-file assertions.

The vendor USB fixture can build an isolated corrected MAME executable for the
existing D11/Neo-controller limitations. It never changes stock workspace MAME.
Those adapters and board-input assumptions are explicit in the test README;
they are not evidence of physical USB wiring or electrical flash behavior.

This qualification does not make flash programming electrically atomic, prevent
the AS3000 hardware power switch, prove every physical chip revision, or permit
hardware SmallROM installation. Production discovery, ownership/provisioning,
installer cuts, publication and UI acceptance remain required before enabling
those operations.
