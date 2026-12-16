# Read Neo's cached flash identification word

For the hash-pinned **Neo 2013 System 3.15** firmware, an eight-byte routine can
read the identification word already obtained by the normal boot query.
It issues **no flash commands**, writes no memory, calls no ROM routine and
changes no interrupt setting. No installation is needed.

## DebugTool

1. Ctrl+G, address `0+`, selects DebugTool's own 256-byte scratch buffer.
   Select hex/nibble input and enter:

   ```text
   70 00 30 38 09 B0 4E 75
   ```

2. Ctrl+I, function address `0+`, no arguments. Select Call and press ordinary
   Enter. DebugTool displays `Return value = 0x0000....`.
3. Report that hexadecimal value and the firmware version. For example, `2257`
   matches the device-code word used by the provisional ST M29W320EB model;
   that example is not a measurement of any physical Neo.

The code is `MOVEQ #0,D0; MOVE.W $09B0.W,D0; RTS`. Only D0 and normal MOVE
condition codes change; other registers and the caller's stack are preserved.
You can instead simply inspect the two bytes at **000009B0** in DebugTool,
without entering or calling any routine.

This reads a **cached device-code word**, not a fresh manufacturer/device ID
pair or a CFI geometry table. It is meaningful only after successful normal
initialization of the identified firmware. Zero, FFFF or an unexpected value
must not be treated as a chip identification. Other ROM revisions need their
own cache-address/meaning verification; older Neo firmware uses a different,
one-byte flash classification. This routine does not determine write voltage,
write protection, endurance, or battery-powered programming reliability.

## Provenance

Newer Neo's main boot entry 417062 calls 4130CC at 417094. The latter authorizes
and calls the RAM-copy erase/query wrapper 412D78 with a NULL sector-begin output
and a capacity output, selecting its query-only path. The copied worker reads
autoselect data with `MOVE.L $400000,D6` at 412FFE, returns D6 in D0 at 41306C,
and 4130F0 stores **D0.W** at RAM 09B0. Thus the cached word is the low half of
the native identification read, not a saved manufacturer/device pair.
The ROM's information-display code also reads it at 41BF08. Size-query callers
can refresh it; it is not immutable hardware state.

See [the caller audit](../native-callers.md). No native flash service was invoked
by this diagnostic work. A failed native query does not establish a valid cached
ID; the short reader deliberately returns the raw word without inventing status.

## Reproduce

From `betawise/`:

```sh
python3 research/flash-b3/audit-native-callers.py
make -C research/flash-b3/chip-info
python3 research/flash-b3/chip-info/check.py
```

The assembly builds with the pinned toolchain to exactly the eight bytes above.
The CPU test uses disposable original-ROM Neo sessions, `-noreadconfig` and a
working directory inside the temporary run. It seeds cache values 2257, FFFF and
0000, then verifies zero extension, D0, SP, other registers, condition codes and
zero flash command writes. **Seeded cache tests do not identify an actual chip
or qualify the emulator's boot-time autoselect implementation.** Generated RAM,
flash, logs and captures are temporary. No screen/model oracle is used.

Result: all three seeded CPU cases and all original-ROM static caller anchors
passed.

## Physical result and emulator validation

The reported cached word is `0x2249`. It matches the Am29LV160DB-compatible
2 MiB bottom-boot layout, with 16, 8, 8 and 32 KiB sectors followed by 31
64 KiB sectors. Fujitsu's matching device shares this ID. The emulator
uses MAME's built-in AMD Am29LV160DB device with CFI support and treats the
upper half of the 4 MiB address window as unpopulated. The manufacturer
and upper-window mapping are emulator assumptions.

Select **AlphaSmart NEO 1 (2 MiB flash, ISP1161)** in MAME or run `mame asneo1`.
It shares System 3.15 with `asneo` and requires the 2005 SmallROM as
`asneo1/smallos3kneorom-2005.os3kos`. A fresh session selects ISP1161.
Existing `asneo1` NVRAM retains its own SmallROM and board selection. It reads the first 2 MiB of older 4 MiB
`flashnv` files and writes back a 2 MiB file. Run the probe from `betawise/` with a
current native MAME build:

```sh
python3 research/flash-b3/chip-info/check-workers.py
```

The probe boots hash-checked original Neo 3.15 firmware with disposable
RAM and flash. It waits for the unseeded cache, calls the original program
and erase wrappers on a scratch sector, checks both returned boundaries and
the entire erased sector, and verifies the programmed neighbor and erased
contents in the emitted NVRAM. It repeats the same checks with the existing
ST profile and reloads a disposable 4 MiB Neo 1 backing file to verify
compatibility. The built-in AMD device uses MAME's erase timer. The
existing ST model completes operations immediately.

[AMD Am29LV160D datasheet](https://cms.nacsemi.com/content/AuthDatasheets/AMDIS02712-1.pdf)
