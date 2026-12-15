# FileManager-private native flash prototype

MAME-only qualification for hash-pinned AS3000 System 3.01 and Neo 3.15.
This directory is not built by the normal FileManager Makefile and adds no SDK
API, production USB command or installable release artifact. The runner creates
a temporary FileManager variant with one diagnostic message handler. Native
`AppletSendMessage` dispatches that handler with FileManager's real A5 context;
the test does not call its entry point with a fabricated applet context.

FileManager uses its own [RAM worker](../flash-engine/README.md). The
measurements here explain the limitations of using vendor code instead.

Keeping a flash backend private to FileManager is appropriate: it centralizes
ownership, geometry checks, journal policy and error handling. This is an API
boundary, not memory protection. Other privileged applets can already issue
flash commands or call private ROM addresses themselves.

## Reproduction

From `betawise/`, with the private firmware inputs used by the bootstrap suite:

```sh
python3 applets/FileManager/tests/native-flash/run.py
```

Requires the pinned OS3K toolchain and Debian `m68k-linux-gnu` compiler/binutils.
The runner builds SDK/FileManager dependencies and checks the native caller
audit. It builds both temporary variants without modifying the ordinary applet
sources or their linker scripts. No localhost socket, network or physical USB
access is required. `--model as3000|neo`, `--case NAME`, `--mame PATH` and
`--output /tmp/new-directory` select diagnostics. Default artifacts are temporary.

The independent RAM driver uses a generated linker script solely for this
test. It is compiled with warnings as errors; `--param=min-pagesize=0` permits
the legitimate low-RAM authorization words. The FileManager adapter uses the
pinned OS3K ABI and existing applet link rules. Existing libgcc emits its known
missing `.note.GNU-stack` warning; the bootstrap and driver compile successfully.

All MAME runs use fresh disposable flash/RAM, their own working directories and
`-noreadconfig`. No Neo screenshots, OCR or model inference are used. The reused
boot driver uses LCD state only to drive startup keys; qualification assertions
are CPU, RAM, NOR, directory and whole-image comparisons.

## Verified native ABI and private guards

| Model | Program wrapper | Erase/query wrapper | Authorization word |
|---|---|---|---|
| AS3000 | `4C2B06` | `4C2B5C` | RAM `086E` |
| Neo 3.15 | `412D1A` | `412D78` | RAM `0892` |

Both use stack arguments:

```c
Program(workerRam, flashDestination, ramSource, byteCount);
Erase(workerRam, address, sectorBeginOutput, sectorEndOutput);
```

A NULL begin output selects query-only behavior. A nonnull begin output
**performs an erase**; it is not a harmless sector-boundary query. On AS3000 the
tested query returns classification 2, not a capacity; Neo returns packed ID
`00202257` and writes capacity through the final output pointer.

The adapter checks the program/erase wrapper-and-worker body CRC at runtime,
in addition to whole-package hash checks and syscall/caller anchors in the
runner. Unknown body bytes reject before authorization or copying the driver.
These are pinned profiles, not a general locator for arbitrary firmware.

The ROM wrappers copy their own workers to RAM `22000`. The independent caller
runs at `24000`, so it can erase FileManager's executing image and finish
restoring it before returning. Guards reject out-of-owned-range and crossing
writes, odd source/destination/count, flash sources and 0-to-1 transitions.
The rewrite admits only the tested chip identity, parses/checks its geometry,
and verifies **before erasing** that the destination is exactly one owned
physical sector. Returned boundaries are a second check, not the safety gate.

The caller checks complete erase and program readback, clears authorization
after calls, and restores CSA and interrupt state. Tests assert real worker
execution in RAM, interrupt masking, worker-buffer canaries and caller A5
restoration. No-cookie calls are deliberately tested without authorization.
The wrappers' own CSA changes do not preserve every incoming setting, so the
outer restoration matters.

## Transaction and failure behavior

This test reuses the independently qualified [SmallROM bootstrap](../../../../research/flash-b3/bootstrap/README.md).
The fixture owns the same destination, journal and scratch sectors. It supplies
an immutable scratch image and recovery capsule; their creation and allocation
are not part of this suite. Initially the journal's first 48 bytes are erased,
so boot can reach FileManager normally despite the capsule farther into it.

The FileManager caller copies scratch to fixture RAM and uses the **native
program wrapper** to write and verify the recovery record, including its commit,
before issuing any destination erase. It then erases and restores FileManager,
verifies the image and programs completion. A failed mutation invokes the
independent RAM capsule before returning to damaged applet code. If that fails,
the caller remains in RAM instead of returning through an incomplete image.

Source storage is AS3000 RAM `4000..1C000`, Neo RAM `40000..50000`. These are
fixture-owned buffers in an empty session, not production allocations. Using
the AS3000 buffer on Neo overwrote live system workspace and broke the callback
return despite correct flash readback; the Neo buffer was moved to the empty
file arena. A production backend must allocate and protect its RAM buffers.

Live interruption cases stop at a native erase confirmation, a programmed
prefix and the verified-before-completion gap. A new process discards SRAM
and CPU state, retaining only NOR, then SmallROM restores the committed image
before the native scanner. Every final flash byte is compared: only the journal
record may differ from the initial complete FileManager/scratch fixture.

Fault injection is explicit and scoped to the relevant driver/worker phase:

- Lost program datum: the write tap supplies all ones for one datum.
- Unerased readback: selected reads report remaining zero bits through the
  native poll and outer verification. This is an observed-array fault model,
  not simulation of the physical erase waveform.
- Program status error on AS3000: real ready status gains error bits.
- Program polling timeout: reads remain not-ready/mismatched until the native
  loop expires. The underlying modeled device can already be ready; this
  does not qualify a physically hung chip or returning to physically busy ROM.
- Unknown identity/CFI, malformed CFI, unexpected sector geometry and changed
  ROM bodies: the relevant read is changed, without rewriting source firmware.

The raw unknown-device case deliberately bypasses the private guard. It detects
an attempted return to the wrapper in ROM whose fetch no longer matches its
opcode, freezes the CPU in disposable RAM and exits. This is a **negative
qualification result**, not a successful or supported call. In particular, the
AS3000 path was observed fetching `8999` where `2E00` was expected. Production
must never enter this path for an unrecognized chip.

A separate `stuck-busy-return` case holds the entire NOR read interface busy
after programming a two-byte prefix. On **both** models the native wrapper
attempts a ROM fetch after its polling limit. The fixture detects that unsafe
fetch and cuts execution; a fresh process then recovers the committed full
image through SmallROM. This demonstrates the wrapper limitation and restart
recovery, not safe return from a genuinely stuck chip. The busy condition is
an explicit read-interface fault model, not an analog flash simulation.

The native code also has important limitations independent of that test:

- Neo rounds odd program lengths upward, potentially reading/programming an
  additional byte. The private guard refuses odd requests.
- Neo's erase loop exits after its limit and reports zero without verifying
  the whole sector. Outer erase verification is required.
- AS3000 programming primarily checks device status, not full byte readback;
  a lost datum can return zero and still fail the outer verification.
- The raw Neo unsupported-CFI path can return an uninitialized status value.
  Do not use a zero/nonzero native result as chip identification.

Native wrappers are therefore useful implementation components, not a complete
safe archive API. True stuck-busy behavior, hardware power/protection, other
chips, journal/scratch creation and rollover, and multi-sector relocation remain
unqualified. No physical installer is provided.

For a production backend, consider reusing the **copied native worker** under
a private RAM supervisor that owns masking, ready-state handling and return
to ROM. Merely putting a RAM caller around a ROM wrapper cannot prevent the
wrapper itself from fetching ROM after its worker returns. The current prototype
qualifies scoped wrapper behavior; it does not remove that remaining busy-state
hazard by changing the firmware.

## Geometry discovery and endurance

The tested Neo ST M29W320EB exposes CFI: `QRY`, primary command set, a capacity
exponent, and erase-region count/block descriptors. The private RAM reader checks
bounds, region sizes, total capacity and the identified chip profile. It obtains
8 x 8-KiB parameter blocks plus 63 x 64-KiB main blocks, totaling 4 MiB.
Malformed data is rejected; a valid-sized map that moves the intended erase
boundary is also rejected before calling the erase wrapper.

## Qualification result (2026-12-14)

43 cases passed their expected outcomes: 21 AS3000 and 22 Neo. This includes
four deliberate negative cases demonstrating unsafe raw wrapper returns, and
eight fresh-process interruption recoveries (six ordinary cuts plus those two
stuck-busy returns). The other outcomes cover the callback/ABI, geometry,
ownership/alignment/source/transition refusals, no-cookie calls, changed ROM
bodies, readback failures, device status errors and polling timeouts.

Observed error results:

| Case | AS3000 native result | Neo native result | Private outcome |
|---|---|---|---|
| Lost program datum | `0` | `FFFFFFFF` | Failure detected; image restored |
| Remaining zero bits after erase | `0` | `0` after 1,000,000 polls | Erase verification failed; image restored |
| Program polling timeout | `FFFFFFFF` | `FFFFFFFF` | Failure reported; image restored |
| Program status error | `FFFFFFFF` | Not this chip's status interface | Failure reported; image restored |
| Unsupported-device raw return fetch | `8999` instead of opcode `2E00` | `FFFF` instead of `2E00` | Raw call rejected as unsafe |
| Persistent whole-chip busy | Attempted ROM fetch | Attempted ROM fetch | Cut and recovered through SmallROM |

All completed cases compare the entire NOR image and check worker bounds,
interrupt state, CSA and caller A5 where the call returns. No emulator source
or command-lane adapter was needed for the current workspace MAME build.
The normal FileManager/SDK build, native caller audit, Python syntax checks
and scoped whitespace checks passed. No commit/push was requested; the full
`make clean`, `make all`, `make check-all` sequence was not run for this isolated
prototype. It remains required before committing. Raw logs, ROM copies and
temporary variants were discarded after summarizing.

The tested AS3000 Micron ID `89998999` uses a small reviewed ID-to-map entry:
16 KiB, 2 x 8 KiB, 96 KiB and 7 x 128 KiB, totaling 1 MiB. The old native
classification alone cannot replace that table. Do not infer an Intel map from
the similar Micron name. CFI can eliminate many per-part geometry tables on
newer chips; it does not eliminate command-set, bus-width or compatibility checks.
No chip-provided record of historical erase counts was established.

### Native polling budgets versus device timing

Reproduce the optional scheduler-time observer with:

```sh
python3 applets/FileManager/tests/native-flash/measure-timeouts.py
```

Four cases passed with read-only timing observers: program timeout and erase
readback failure on each model. Times are MAME emulated time, not host elapsed
time or physical measurements. The current clocks are AS3000 16 MHz and Neo
33,161,216 Hz. Actual bus wait states and hardware clocks still need validation.

| Path | Native loop limit | Emulated limit | Manufacturer comparison |
|---|---|---|---|
| AS3000 Micron byte program | 500,000 countdown, 499,999 busy reads | 1.812508 s per byte | Micron does not state an individual-byte maximum in the inspected sheet |
| AS3000 Micron sector erase | 1,000,000 countdown, with 1,000-spin delay per poll | About 2,003 s / 33.4 min, extrapolated | Main-block maximum 14 s |
| Neo ST word program | 10,000 failed comparisons | 24.127945 ms per word | Maximum 200 us per byte/word |
| Neo ST sector erase | 1,000,000 failed comparisons | 1.568103 s per block | 64-KiB block maximum 6 s, typical 0.8 s |

The AS3000 erase figure extrapolates its measured 2.003375-ms interval rather
than executing a half-hour timeout. Neo program timing stops at the next
word's unlock command: measuring to the wrapper return would incorrectly
include programming the remaining buffer. Neo continues after marking a word
failed, so the entire call can take much longer than one word's limit.

Micron Rev. E Tables 15/16, printed p.24, were visually checked: `tWED1=2 us`
is in the **minimum** column; it is not a maximum program time. Table 16 gives
2.8-s typical main-block erase at 3.3 V VPP, 14-s maximum, and 1.5-s typical
whole-main-block programming without a listed maximum. ST Table 6 was also
visually checked and gives 200-us maximum programming and 6-s maximum block
erase (worst-case temperature/VCC/endurance conditions described by its notes).

The model therefore exposes a possible Neo erase-deadline problem relative to
the published worst case. This is not yet proof of the physical firmware's
elapsed limit. A production RAM supervisor should use a clock-based deadline
covering the device's datasheet/CFI maximum with margin, check proper status,
and never treat deadline expiry as permission to fetch ROM while still busy.

Manufacturer sources: [ST M29W320ET/EB](https://www.mouser.com/datasheet/2/389/stmicroelectronics_M29W320ET%2CEB-1206358.pdf)
CFI tables and program/erase characteristics;
[Micron MT28F008/800B3](https://media.digikey.com/pdf/Data%20Sheets/Micron%20Technology%20Inc%20PDFs/MT28F%28008%2C800%29B3.pdf)
features and memory map. Both specify 100,000 erase/program cycles per block
(Micron describes 100,000 erase cycles). One erase per day would take about
274 years to reach 100,000; ten per day about 27 years. That arithmetic is not
a lifetime guarantee for aged hardware, temperature or supply conditions.

First placement is not ruled out by expected historical wear. Past use is
unknown, and a vendor erase-all can wear later sectors too. Frequent future
collection/journal traffic matters more than assuming a handful of prior
installs. Rotate spare/journal roles rather than creating a permanently hot
metadata block. Code, alignment, spare and journal capacity remain distinct.

## Moving applets upward

Moving the chain upward from high addresses toward low addresses is the correct
overlap direction for an upward shift. Flash still requires a recoverable
sector replacement, not a direct `memmove`: stage and verify the complete
replacement before erasing its destination, preserve neighbors and record
source/destination, generation and progress durably. Mixed boot sectors and
unaligned applet boundaries require reconstruction from multiple source spans.
Require enough owned tail/workspace and reject system-sector intersections.

FileManager's next invocation cannot be the only recovery mechanism: a torn
earlier header can prevent it from being registered, and relocation can erase
its old executable address. SmallROM must finish recovery before scanning.
The current bootstrap's one fixed destination is insufficient for this job.
A multi-sector operation needs a persistent overall pending state in addition
to the individual-sector commit; completing one sector must not prematurely
allow the scanner to see the chain midway through relocation.

After moving the chain, publish the valid archive container at the freed front
and restart from RAM into the rebuilt directory. Do not return to FileManager's
old code address. The journal, recovery capsule and scratch must remain findable
outside sectors being moved. This is the recommended next design, not an
implemented compactor or self-relocating installer.
