# Flash callers rooted in public syscalls and boot

Read-only follow-up on the three original ROMs pinned by the
[ABI inventory](../abi-audit/rom-inventory.json). Addresses below are runtime
addresses, not package offsets. No program, erase, calibration or contrast-write
service was invoked. The [reproducer](audit-native-callers.py) checks original
hashes, actual syscall-table entries and reviewed JSR/BSR edges; it does not
infer execution coverage from those static checks.

## Public battery diagnostic reaches the programmer

All three ROMs' **slot 77 / A134**, `BatteryDiagnostic`, contain a factory
calibration branch (selector 42) that eventually programs the calibration
longword at flash 4003F0:

| ROM | A134 target | Programming call site | Authorization thunk | Program wrapper |
| --- | --- | --- | --- | --- |
| AS3000 3.01 | 4D23AC | 4D2548 | 4C2ADC | 4C2B06 |
| Neo 2005 3.01 | 5D6410 | 5D65AC | 5C28FE | 5C2928 |
| Neo 2013 3.15 | 427870 | 427A0C | 412CF0 | 412D1A |

Each thunk writes DEADF00D to its ROM-specific authorization RAM word, forwards
four longword arguments, and calls the wrapper. Ordinary callers push length,
source, flash destination and worker scratch RAM. The wrapper copies its worker
from ROM to caller RAM and invokes it with interrupts masked. The pair of helper
routines previously left unqualified in the service notes are now decoded and
byte-checked: the first returns SR and ORs 0700 into SR; the second restores the
supplied SR. Their entry pairs are AS3000 4D12C4/4D12CC, Neo05 5D5310/5D5318,
and Neo13 426758/426760. This establishes their instruction effects, not full
flash-worker safety or error behavior.

The actual syscall table entries equal the reviewed A134 targets; none of these
program/erase wrappers or authorization thunks is itself an entry in the audited
tables. The battery service is therefore a **read-only code-location anchor**,
not an arbitrary-address flash syscall. Do not invoke factory calibration to
locate or identify flash: it samples hardware and can persist calibration.

## Newer Neo has a second syscall anchor

**A2B8 / slot 174**, `CallSysInt`, reaches 425F42. Its sparse selector table maps
`SYS_INT_INIT_CONTRAST_BIAS = A000` to branch 426048. The JSR at 426050 targets
422D56, whose JSR at 422D8A reaches the same authorization thunk **412CF0**.
This branch may program the contrast byte and Y marker at 4003F4..4003F5 if
they are erased. It is not a harmless discovery call. Read the code from the
resolved syscall entry instead. This path was verified for Neo13 only; the
older CallSysInt implementations do not establish the same contract.

Newer boot also reaches the programmer during native battery initialization:
41716A calls 42707A, containing programming sites 4271C2 and 42720A. These can
persist missing calibration copies. Merely sharing a boot caller does not make
that initialization routine safe to rerun in an applet.

## Erase/query is rooted in boot and Manager

| ROM | Boot call -> native initialization | Query call -> erase/query wrapper |
| --- | --- | --- |
| AS3000 3.01 | 4C74AA -> 4C3038 | 4C306E -> 4C2B5C |
| Neo05 3.01 | 5C6CFC -> 5C2E84 | 5C2EBA -> 5C2986 |
| Neo13 3.15 | 417094 -> 4130CC | 4130E8 -> 412D78 |

The older boot initializers pass NULL output pointers to the wrapper's query
path before rebuilding applet state; do not call those initializers merely to
obtain an erase function. Neo13's early query passes NULL sector-begin output,
a capacity output and scratch 0490; its worker's test at 413012 distinguishes
query from erase. Later native initialization also calls the wrapper at 413132
with both outputs NULL. Neo13 saves the returned identification low word at
**09B0** (4130F0 and 41313A). Older firmware instead saves a one-byte flash
classification at AS3000 **0984** or Neo05 **0980**, with different semantics.

System/Manager has direct write and erase callers too. The audit pins applet
program sites AS3000 4C10D6/4C151A, Neo05 5C0F7C/5C13C0 and Neo13
4110DA/41151E. Erase callers include AS3000 4C2114, Neo05 5C1FBA and Neo13
41212C. Their host protocol entry and applet-allocation assumptions make them
poor interfaces for arbitrary archive writes.

## What this means for discovery

A broad scan of all ROM bytes is unnecessary for the known images. Start from
an identified ROM's A-line dispatch table, resolve the public A134 entry, and
follow the verified calibration call to its authorization thunk and program
wrapper. Newer Neo's A2B8 path provides a second cross-check. Boot's reviewed
query caller anchors erase/query independently. Wrapper literals identify the
worker source and exclusive copy-end, so copying a guessed fixed byte count is
unnecessary.

These remain private code relationships, not a version-independent ABI. A
runtime locator for unknown firmware would still need instruction decoding,
bounded function/control-flow analysis and unique structural validation. The
A-line exception handler/table extraction also requires checking its format;
its dispatch mask/table size differs by ROM generation. Do not assume that the
same syscall implies the same helper offsets, worker ABI, chip command set,
status values or erase geometry. Initially use the hash-qualified relationships
above, reject unknown ROMs and qualify native workers against flash models
before enabling writes. This follow-up implements static validation, not a
production dynamic locator or a flash backend.

## Reproduce and result

```sh
python3 research/flash-b3/audit-native-callers.py
```

PASS on AS3000 3.01, Neo05 3.01 and Neo13 3.15: original hash and A134 entry,
25 reviewed call edges total, authorization cookies, worker-copy literals and
SR mask/restore helpers. Neo13 additionally passes the A2B8 sparse selector and
cached-ID/query branch anchors. This is static coverage, not execution of flash.

For an immediate physical check, use [the eight-byte cached chip reader](chip-info/README.md).

## FileManager-native execution follow-up (2026-12-14)

The [private FileManager prototype](../../applets/FileManager/tests/native-flash/README.md)
now executes the AS3000 and Neo 3.15 wrappers through a real applet callback
in disposable MAME. It establishes the stack ABI as
`Program(workerRam, destination, source, byteCount)` and
`Erase(workerRam, address, beginOutput, endOutput)`. NULL begin selects query;
nonnull begin erases. The prototype checks chip geometry and ownership before
calling, verifies readback, and uses the independent SmallROM/RAM recovery path.

This does not qualify raw wrappers as a safe general API. Unknown-device fault
tests reproduce returns toward ROM while the chip remains in ID/CFI mode;
Neo erase polling can report zero after its limit; AS3000 programming can
report zero despite a lost datum. The private prototype rejects unknown
profiles and contains failed mutations before returning to applet code.
Physical stuck-busy behavior and other devices remain unqualified.

A whole-NOR busy read-interface fault test also observes the wrappers trying
to fetch ROM after their native polling limits on both models. Cutting there
and restarting recovers through SmallROM, but the raw call cannot safely return
while busy. Prefer a private RAM supervisor around the copied native workers
for a production backend; a RAM caller alone cannot guard the ROM wrapper's
own post-worker instruction fetch.
