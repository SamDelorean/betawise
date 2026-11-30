# CoWriter reference build verification

2026-11-30. Applet source checkpoint: `5d15151` (CoWriter BetaWise 0.2f,
selected journal). No applet editing or history code changed during this
packaging investigation. The replacement applet has not been started.

Current implementation: the table is bounded by `__os3k_fixups_end`, accepts
RAM offset zero, and needs no sentinel or RAM reservation. CoWriter now uses
the default optimizer. The investigation below records the earlier workaround.

## Failure and ownership

The default optimizer eliminated the entire GOT. The first initialized-data
pointer consequently landed at A5 offset zero. `fixups.py` correctly rejected
it because zero terminates the runtime fixup table; accepting that offset would
silently leave pointers unrebased.

The local fix reserves four bytes before ordinary initialized data when no GOT
already occupies that space. GOT size remains zero; direct-entry resources retain
their zero-RAM contract. Both linker layouts were exercised. The fixup validator
and startup/table encoding remain unchanged.

**The linker reservation and optimizer regression changes are deliberately left
uncommitted for the optimizer chat.** The CoWriter verification commit does not
contain them. The applet Makefile now defaults to the
non-optimized fallback below until that optimizer fix lands, including when the
parent make exports OS3K_FIXUPS=1. Explicit command-line selection still wins. The optimized result
here is a verified working-tree build, not a claim that the pending fix is already
part of the checkpoint.

## Builds

From the workspace root, the default build with the pending linker fix is:

```sh
make -C betawise/applets/CoWriterBetaWise OS3K_FIXUPS=1
```

The independently verified fallback uses the committed linker script and needs
no zero-offset reservation:

```sh
make -C betawise/applets/CoWriterBetaWise OS3K_FIXUPS=0
```

For that check, the script from `git show 5d15151:os3k/os3k.lds` was written to
`/tmp/cowriter-reference-stock.lds` and passed as `OS3K_LDS`, with
`BUILD_DIR=/tmp/cowriter-reference-plain`. This excludes the pending reservation
from the fallback result.

| Build | Image bytes | Static RAM bytes | GOT bytes | Data fixups |
| --- | ---: | ---: | ---: | ---: |
| Default optimized journal | 25,886 | 736 | 0 | 10 |
| Non-optimized journal, committed linker | 27,244 | 1,244 | 512 | 10 |

SHA-256 of the default production image:
`eb796a0d600f09ade2a551f9e886ac08b56f6fa3569fd828fcc8a4e18ba7f45c`.
SHA-256 of the fallback image:
`fd6c97a4242b436e81c8e082996140802dc76cc0e8da0f4a846876f0f0f2e9d8`.
SDK archive used:
`a7329e346aed82d031cc8fb5af479bfe338e1c03516d4764fd5ef0f65740b2f5`.
These describe the recorded SDK/toolchain state, not arbitrary future builds.

## Verification

The runner now supports `--optimized` and `--app-build`. Previously it always
built with `OS3K_FIXUPS=0`, which could not detect this failure. Prebuilt testing
copies the matching ELF/image pair unchanged and retains its hash with each run.
See the [applet commands and constraints](../../applets/CoWriterBetaWise/README.md#deterministic-verification).

- The unchanged default production image passed **21 suites, 281 checkpoints
  and 264 exact bitmap comparisons**. Every retained CoWriter image has the production
  SHA-256 above. Suites: `markdown`, `punctuation`, `editing`, `navigation`,
  `lists`, `wrap`, `large`, `undo`, `clear-recovery`, `find-history`,
  `find-hidden-gap`, `native-tools-blocked`, `backspace-repeat`,
  `backspace-stress`, `backspace-phrase`, `viewport`, `viewport-wrap`, `context`,
  `font-system`, `replay-bytes` and `pressure`.
- The optimized test-instrumented build passed `undo` (30 checkpoints) and
  actual firmware-RAM `memory` pressure (5). A separate optimized 256-byte
  history build passed `reject` (3). An initial batch requested `reject` with
  the default budget; the runner rejected that invalid configuration before
  launch. The corrected small-budget run is the rejection qualification.
- `python3 tests/qemu/test_elf_reader.py` passed all five tests, including four
  real m68000 startup executions across both linker layouts with zero/retained
  GOTs. ROM/RAM pointers rebase correctly; null/scalar data remain unchanged;
  both direct-entry layouts retain zero RAM. These test changes remain pending
  with the optimizer fix.
- `python3 tests/qemu/relative-fixups.py` passed its executable GOT/CCR checks,
  near/far references, custom layout, alignment/table-count fallbacks and build
  controls. Its table-count expectation now follows the actual data symbol,
  rather than assuming a fixed offset of four. That change is also uncommitted.
- Canonical `python3 tests/mame/asneo/check.py` passed all nine default cases
  (91 offline assertions): Backspace, editing, terminal, history, completion,
  interrupts, modes, Logo text and Logo graphics. Current sources were rebuilt;
  graphics used the maintained independently authored bitmap references.

For example, reproduce a production-image test from the workspace root:

```sh
python3 betawise/tests/mame/asneo/check-cowriter.py --case undo \
  --app-build betawise/applets/CoWriterBetaWise/build/journal \
  --output /tmp/cowriter-reference-undo-new
```

For the instrumented build, use `--optimized --case memory` without
`--app-build`; for rejection use `--optimized --case reject
--history-budget 256`. Use a fresh output directory for each invocation.

## Evidence and limits

Raw controller RAM, cursor/file state, bitmap comparisons, expected source,
logs, binaries and manifests remain under `/tmp/cowriter-package-reference/`
and `/tmp/cowriter-package-fix-{undo,memory,reject,sdk}/`. Build/proof logs are
`/tmp/cowriter-package-fix-build.log`, `/tmp/cowriter-reference-plain.log` and
`/tmp/cowriter-fix-relative-tests-2.log`. Outputs are disposable and can be
regenerated with the maintained runners; generated firmware/build products are
not committed as research sources.

Neo tests use disposable flash/RAM and deterministic local glyph/bitmap and
source/cursor assertions. They do not use screenshots or model inference as an
oracle. This verifies the CoWriter reference and packaging, not hardware USB
Send, NEO Manager interoperability or the future A000 replacement.

## CI packaging correction

The prior fixup correction skips resolved zero-valued absolute constants. It
does not make a nonzero pointer stored at RAM offset zero representable: zero
still terminates the runtime fixup table. CI exposed the difference because
it uses only committed sources, without the pending linker reservation.

The reference applet now sets `OS3K_FIXUPS = 0` before including the common
rules. Unlike `?=`, this overrides a parent make's exported default of 1.
An explicit command-line `OS3K_FIXUPS=1` remains available for optimizer tests.
This is an applet-local build policy; no linker reservation, optimizer changes,
or weakening of the fixup validator is included in the checkpoint correction.

A clean local clone reproduced the exact CI error with committed tools, SDK and
linker. Copying only the corrected CoWriter Makefile made the build succeed
with `OS3K_FIXUPS=1` exported in the environment, matching parent-make behavior.
The resulting 27,244-byte image has SHA-256
`fd6c97a4242b436e81c8e082996140802dc76cc0e8da0f4a846876f0f0f2e9d8`,
identical to the previously verified non-optimized reference above. Logs:
`/tmp/cowriter-ci-reproduce.log` and `/tmp/cowriter-ci-fixed.log`.
