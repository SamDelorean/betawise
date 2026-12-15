# SmallROM bootstrap prototype

Emulator-only implementation for the pinned AS3000 and Neo 3.15 ROMs.
There is no hardware installer, distributable patched ROM, SDK change or
production FileManager integration. Input firmware and saved sessions are
never modified. Firmware hashes are checked before constructing disposable
flash images.

## What it implements

The normal SmallROM handoff calls a six-byte JMP in its own blank tail.
That trampoline reaches a 472-byte bootstrap elsewhere in the same tail.
The operand change only clears bits; the fixture verifies the original
operand and erased destination before patching its private image.

| Image | Original handoff | New handoff | Bootstrap | Tail limit |
|---|---|---|---|---|
| AS3000 | `004FFF98` | `00403F98` | `00403A96` | `00404000` |
| Neo 3.15 | `0046FF98` | `00405F98` | `0040581A` | `00406000` |

The wrapper saves registers and SR, masks interrupts, checks a committed
48-byte recovery record, validates CRC32 and fixed ownership bounds, and
copies an independently linked recovery capsule to RAM at `00020000`.
It verifies that RAM copy before calling it. The capsule is 554 bytes on
AS3000 and 546 on Neo. It has no A5, syscall, applet directory or main-ROM
dependency. All instructions executed while NOR is in command/status mode
come from RAM. Tests assert interrupt masking at every recovery flash write.

The capsule restores one destination sector from a durable scratch copy.
It verifies erase and programming, verifies the complete destination CRC,
then clears the completion field. On restart it repeats an incomplete
restore, or skips erasing a destination whose CRC already matches. A torn
completion field is retryable. Flash command errors return to the vendor
updater after restoring array mode; polling exhaustion stays in RAM.

An empty journal or a completed record continues the original handoff.
An invalid nonempty record calls the same USB/GPIO initialization and updater
routines as the service-key path, before the
main-ROM applet scan. The `400420` warm entry takes a stack argument and
is insufficient by itself for this fallback. The normal vendor service chord and ERNIE password
remain ahead of the patched handoff.

## Deliberate prototype limits

This is the recovery primitive for compaction, not a compactor. The harness
prepares the committed scratch image and journal; it does not implement
their creation, reclamation, rollover or applet reservation. The following
fixed sectors belong exclusively to each disposable test image:

| Model | Destination | Journal/capsule | Scratch |
|---|---|---|---|
| AS3000 | `408000..420000` (96 KiB) | `480000..4A0000` | `4A0000..4C0000` |
| Neo | `470000..480000` (64 KiB) | `7E0000..7F0000` | `7F0000..800000` |

FileManager is padded to at least one sector and followed by AlphaWord.
Only the first sector is restored. Any remaining FileManager bytes must
stay unchanged along with the rest of flash. Boot qualification checks
native registration of both addresses and the firmware initialization
marker. It does not claim UI or screenshot validation.

Only the emulated byte-wide Micron AS3000 profile and word-wide ST Neo
profile are implemented. Other flash parts, hardware timing, brownout
behavior and physical installation are not qualified. In particular, no
claim is made that programming the SmallROM hook itself is power-fail safe.
The AS3000 On/Off hardware finding still applies: masking interrupts does
not keep its power latch on.

## Reproduction

Run from `betawise/`. Requires the private firmware inputs named in
`run.py`, workspace MAME, the FileManager build dependencies and Debian's
`m68k-linux-gnu` compiler/binutils. The bootstrap uses a separate linker
script generated in the disposable output directory; applet/SDK linker
scripts are unchanged.

```sh
python3 research/flash-b3/bootstrap/run.py --case recover
```

With no output argument, artifacts are temporary and removed automatically.
Use `--output /tmp/bootstrap-check` only for debugging, with a new directory
for each invocation. `--no-build` reuses an existing FileManager build but
still rebuilds the bootstrap. Select cases with `--case` and models with
`--model as3000` or `--model neo`.

The default case matrix also includes USB checks requiring localhost sockets
and the disposable emulator variant described below. To run all cases:

```sh
python3 research/flash-b3/bootstrap/build-emulator.py /tmp/bootstrap-mame
python3 research/flash-b3/bootstrap/run.py --mame /tmp/bootstrap-mame/mame
```

No PyUSB or physical device is opened. MAME runs from each disposable case
directory with `-noreadconfig`. Live-cut cases exit at observed erase,
program-prefix or pre-completion events, discard RAM, and start a fresh
MAME process with the persisted NOR. The synthetic torn-erase case supplies
a partially erased destination independently of emulator erase timing.

## Qualification and emulator limitations

Stock workspace MAME passed 15 cases per model: baseline, full restore,
synthetic torn erase, partial programming, already verified destination,
partially written completion field, completed record, five invalid-record/source
cases, and three live cuts.
Each successful restore compares the entire flash image against the exact
expected result; only the destination and completion field may change.
Invalid records execute no capsule flash commands.

The combined result is 30 recovery/record cases, 80 hook-bit patterns and
six USB cases. Bootstrap compilation uses `-Wall -Wextra -Werror`; Python
syntax checks and scoped whitespace checks also passed. SDK/FileManager
dependencies were built for the fixture. The full `make clean`, `make all`,
`make check-all` sequence was not run for this isolated research prototype;
no commit or push was made. It remains required before committing.

The six vendor USB cases passed on the isolated corrected emulator: manual
entry and buffer upload, entry with an erased normal trampoline, and automatic
fallback followed by native sector erase/program/readback, journal clearing
and normal boot, on each model. Protocol versions are AS3000 `0220` and
Neo `0230`; their control packet sizes are 8 and 64 bytes respectively.
Whole-flash comparisons also reject collateral vendor repair writes.

All 64 AS3000 and 16 Neo combinations of the cleared hook-operand bits
passed native service-key/password entry in stock MAME. These are logical
bit-pattern tests, not qualification of interrupted physical programming.

The vendor USB checks use native SmallROM keyboard, password, enumeration
and command handling. They do not inject a CPU PC, fake a ROM return value
or fabricate USB acknowledgments. The independent broken-trampoline case
checks that the service path still works when the normal handoff is unusable.

The current emulator needs explicit USB fixture corrections for these old
native updater paths. `build-emulator.py` builds a separate executable and
leaves workspace MAME and sources alone:

- AS3000 D11 bus reset enables its embedded function at address zero.
- Neo even-byte MMIO accesses reach the low controller byte, as expected
  by SmallROM's byte-access routines; word accesses remain unchanged.
- Neo VBUS status follows physical cable power independently of OTG_DISABLE.
- Neo device-enable survives bus reset while its address is cleared.
- Neo Buffer Length drives automatic TX validation and RX buffer clearing.

The Lua fixture supplies unmodeled Neo PF1 cable sense and PG7/PK1 computer
identification inputs only after the socket peer attaches power. These are
board-model assumptions, not physical wiring verification. The updater
itself still performs controller initialization and all transfers.

Controller references: Philips [PDIUSBD11 datasheet](https://nedopc.com/catalog/PDIUSBD11.pdf),
Set Address/Enable; ST-Ericsson [ISP1763A datasheet](https://media.digikey.com/pdf/Data%20Sheets/ST%20Ericsson%20PDFs/ISP1763A.pdf),
Address register section 11.2.1, MODE/OTG register definitions, and FIFO
automatic validation/clearing in sections 11.3.3–11.3.4. The Neo
byte-lane adapter still requires hardware confirmation.

This experiment covers one sector only. See the [implementation
plan](../implementation-plan.md) for the multi-sector transaction and
remaining hardware qualification. Never install this prototype on a device.
