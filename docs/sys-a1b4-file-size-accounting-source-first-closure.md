# SYS_A1B4 / A1B4 — file size/accounting query family

Status: mechanically and semantically closed from the three canonical System 3 generations. This file is a reconciliation companion to `docs/sys-a1b4-size-accounting-source-first-closure.md`, which is the primary closure record. The original vendor symbol and selector names were not recovered, so the neutral `SYS_A1B4` name and numeric selectors are retained.

## Correction 2026-12-01: `0xFE` / `0xFF` sum the maximum, not the minimum

Earlier versions of this closure stated `min(current_size, min_size)` for `0xFE` and `0xFF`. That was a misreading of the branch direction, and the 96/96 static regression encoded the same misreading as its expected result. Re-disassembly of the same handler bytes (raw handler SHA-256 unchanged: AS3000 `d48f8ef3…`, NEO 2005 `568c7242…`, NEO 2013 `a650bbf6…`; ROMs `732dca63…`, `5f550e48…`, `32fe55bb…`) shows the identical per-descriptor loop body in all three generations:

```text
move.l  (4,a4),d0      ; d0 = current_size (+0x04)
cmp.l   (16,a4),d0     ; compare with min_size (+0x10)
bls.s   +4             ; current_size <= min_size (unsigned) -> take min_size
add.l   d0,(a6)        ;   accumulate current_size
bra.s   +6
move.l  (16,a4),d0
add.l   d0,(a6)        ;   accumulate min_size
```

So each descriptor contributes `max(current_size, min_size)`: the space it actually occupies, including the reserved floor. This agrees with isotherm/betawise `FILE_SIZE_FOLDER_WITH_RESERVATIONS` / `FILE_SIZE_ALL_WITH_RESERVATIONS`.

## Correction 2026-12-01 (reconciled with betawise/betawise#15 audit (isotherm, 2026-11-20: three-ROM static paths plus 301 directed MAME cases on AS3000 3.01 and Neo 3.21; evidence in `research/syscalls/file/issue-15.md` of that repository))

Ordinary-path failures return the resolver status, confirmed live as **-1/-7**, so the result must be declared signed (`int32_t`); `uint32_t` hides the error meaning.

## Contract

```c
int32_t SYS_A1B4(uint16_t file_id_or_selector); /* corrected 2026-12-01 */
```

For an ordinary resolvable token, the call returns `descriptor.current_size`. The reserved selectors provide additional read-only accounting views:

- `0xFC`: resolve token `0` (the active descriptor) and return its recoverable/previous-size state.
- `0xFD`: sum `current_size` across descriptors in the current file group/folder.
- `0xFE`: sum `max(current_size, min_size)` across descriptors in the current group/folder.
- `0xFF`: sum `max(current_size, min_size)` across the complete descriptor table.

The descriptor field at `+0x10` is `min_size` / minimum allocation; older provisional “accounting threshold” wording is superseded by the A1E8 reconstruction.

For the ordinary path and the `0xFC` path, if descriptor resolution fails, A1B4 preserves the resolver-provided auxiliary result/status rather than forcing a fabricated zero. The complete catalog of resolver error values remains intentionally unspecified.

The operation is read-only. It does not alter descriptor state, cursor, sizes, or registered live mirrors.

For an ordinary resolvable token:

```text
SYS_A1B4(file_id) + SYS_A1B0(file_id) == SYS_A1BC(file_id)
```

because ordinary A1B4 returns `current_size`, A1B0 returns `max_size-current_size`, and A1BC returns `max_size`.

## Evidence summary

The public A1B4 handler is 0x102 bytes in AlphaSmart 3000 System 3 (2005), NEO System 3 (2005), and NEO System 3 (2013). Direct firmware revalidation confirms identical selector dispatch and aggregate rules modulo relocated private data/call targets and diagnostic metadata. Firmware contains 53 direct absolute internal calls in AS3000, 53 in NEO 2005, and 57 in NEO 2013, in addition to the A-line vector.

Historical SmartApplet correlation includes ordinary file tokens, the clipboard token `0x00CB`, and direct uses of the reserved accounting selectors. Early `FileModule.c` supports the underlying size/old-size descriptor lineage but does not supply a trustworthy modern public symbol for this combined query.

## Confidence

- **CONFIRMED:** ABI `uint32_t(uint16_t)`; ordinary current-size query; `0xFC` active recoverable/previous-size query; `0xFD` group current-size sum; `0xFE` group `max(current_size,min_size)` sum; `0xFF` table-wide equivalent; `min_size` field interpretation; read-only semantics; equivalent behavior across all three canonical firmware generations.
- **STRONG INFERENCE:** the reserved selectors are internal storage/accounting views.
- **UNKNOWN:** original vendor function/selector names and complete resolver error-value catalog.

Canonical static regression: **96/96 PASS**. Dynamic/emulator verification remains specified separately and is not claimed as executed here.

## Reconciliation note

An earlier draft of this companion file incorrectly simplified unresolved ordinary/`0xFC` paths to a forced zero and quoted a narrower 66/66 harness. Direct firmware revalidation in the primary closure record supersedes those statements: resolver auxiliary status/result is preserved, and the canonical regression is 96/96 PASS.
