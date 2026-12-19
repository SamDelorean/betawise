# Editor differential fuzzing

This compares the [archived CoWriter companion](../../../../research/markdown/RESEARCH-RETENTION.md)
and native editor in
**disposable MAME state** against the installed GtkSourceView 4 text/undo engine
(the engine linked by local Mousepad). It is API-level editing fuzzing, not a
recording of physical keyboard scanning. The existing AlphaWord UI regressions
cover the physical-key path separately.

## Reference and properties

`generate.cjs` uses fast-check, with a locked dependency version and reproducible
seed, to generate 2–5 initial edits plus 0–5 randomly interleaved edits/undo/redo.
Edits include insertion, Backspace deletion and selection replacement. Positions
are biased toward document start/end and the penultimate character as well as
interior positions. Strings contain ASCII letters, spaces and Markdown punctuation.
Markdown, smart punctuation and automatic lists are disabled for equivalence.

`gtk-oracle.py` calls **GtkSourceView's real insert/delete/undo/redo APIs** and
checks every resulting buffer against simple splice semantics. Each initial edit
is one transaction: N undos restore the exact initial visible text and N redos
restore the final visible text. A new edit after undo must discard the redo branch.
The subsequent random walk also compares each intermediate buffer.

GtkSourceView 4 merges adjacent single-subaction user groups. Inside each explicit
`begin_user_action` / `end_user_action`, the oracle adds/removes a temporary marker
to prevent that merging. The marker never appears in an expected buffer or in
Neo input. This tests defined transaction boundaries, rather than assuming two
editors have identical natural typing-group policies. Undo caret expectations are
specified separately: replacement selects backwards, so its pre-edit caret is
at the selection start. The reference supplies **buffer** expectations; it does
not supply a GtkSourceView screen/cursor oracle.

Chromium was audited first. In this environment, inserting `u`, deleting it,
inserting a space, undoing three times and redoing three times lost the space
on redo, using both execCommand and actual CDP input. GtkSourceView passes that
reduced case. Browser experiments are retained as diagnostics; the accepted fuzz
reference is GtkSourceView 4.8.4, also linked by Mousepad 0.5.10 here.

## Real-device-code runner

`check-editor-fuzz.py` retains a **test-only** `FuzzTest.inc` driver. Its header
says TEST ONLY, revision 0.0t. `FUZZ_TEST=1` is required; normal 0.2c builds contain
neither the test message nor `g_fuzz` nor the driver. The normal image was checked
byte-for-byte against the previously accepted 0.2c image.

The runner enters through firmware `AppletSendMessage`, preserving the proper
applet context. Each input executes the actual companion hooks and native ROM
editor/scanner routines. Position changes use the existing source-position/native
scan APIs; replacement uses real Shift+Left events and typing. Explicit navigation
boundaries separate transactions. Normal native operations already update layout;
the batch driver avoids an additional outer repaint after every event.

Each operation independently checks the entire visible buffer, source-caret
ordinal, reviewed-font cursor x/y, encoded-packet framing, native A7 gap sentinels
and persisted source count. The small guest decoder does not use the production
Markdown lexer/count cache. The current linker rejects GOT sections. Historical builds
with a GOT retain the write watch for invalid execution context.
The host independently decodes every final file and verifies its
buffer, caret, selection state, root count and paired inline boundary identities.

Every case saves its full raw file and 94-byte editor descriptor in `records.bin`,
and operation counts/errors in `steps.jsonl`. Failure files preserve the raw
file, editor, diagnostics, registers and stack. Selected, independently chosen
unselected states also have exact complete-screen bitmap comparisons. These use
reviewed BDF profiles, native cursor hide/restore with preserved registers/scratch,
three identical LCD RAM/flag samples, and independent cursor checks **before**
hiding. No model inference or screenshot guessing is involved. Most fuzz states
have buffer/cursor assertions, not complete viewport-pixel assertions.

Default cases reset the disposable file/history using native file/editor APIs
and restore its fonts and dimensions. `--carry-history` instead retains earlier
transactions and stresses retirement across cases. That is a separate stress
mode: arbitrary case reduction must retain any preceding history needed to fail.
All sequences remain below the sixteen-level bound for the undo-all property.
This is intentionally a short, single-line ASCII corpus; multiline layout,
reserved CP1252 source bytes, keyboard repeat and Markdown formatting retain their
separate UI regression cases.

## Run and reproduce

From the workspace root, with the SDK, fonts, firmware and MAME already built:

```sh
npm ci --prefix betawise/tests/mame/asneo/editor-fuzz
node betawise/tests/mame/asneo/editor-fuzz/generate.cjs /tmp/editor-fuzz 20261127 2000
python3 betawise/tests/mame/asneo/check-editor-fuzz.py \
  --cases /tmp/editor-fuzz/cases.json --output /tmp/editor-fuzz-inline \
  --history inline --terminal --limit 1000 \
  --sdk-lib betawise/os3k/build/libos3k.a \
  --font-image betawise/fonts/build/BetaWiseTerminal-Medium/BetaWiseTerminal-Medium.OS3KApp
```

Repeat the last command with another output directory, `--history journal`,
`--offset 1000 --limit 1000` to cover the other half. Omit limit/offset to run all
2,000 against either backend. Outputs must be new directories. `--terminal` uses
the canonical 6x8 Terminal profile; omitting it uses the reviewed Sans Small
profile and requires the corresponding font image.

`shrink.cjs --failure RUN --output NEW --sdk-lib SDK --font-image FONT --terminal`
reduces an isolated returned guest failure using the same fast-check arbitrary
and GtkSourceView oracle. Add `--app-source SOURCE` for an isolated mutant. It
requires the same guest error; reference/infrastructure errors abort reduction.
Exact already-verified failing **wire prefixes** can be cached because records
are consumed strictly forward and future records have no side effects before
failure. The report distinguishes actual native trials from cache hits. The
bounded reduction can return an interrupted, reduced case without claiming it
is minimal. Every native trial and its artifacts are retained.

`--verify-only --allow-prefix --limit N` is explicitly for validating a stopped
stress-run prefix. It uses existing references, rejects any logged guest failure,
and labels its acceptance as a prefix; it is not a full-target pass.

## Actual recorded sessions

[KUPA-KEYS](https://huggingface.co/datasets/ALTACambridge/KUPA-KEYS) is also a Git
remote and can be a submodule directly, despite not being hosted on GitHub. Its
large CSV files require large-file tooling. `kupa-manifest.json` instead pins the
Git revision, exact sizes and upstream LFS SHA-256 checksums. Import both tasks:

```sh
npm --prefix betawise/tests/mame/asneo/editor-fuzz run corpus:download -- --directory /tmp/kupa-keys
```

The download is opt-in; ordinary fuzz runs require no dataset download. Existing
files are reused only after checksum verification. Add `--offline` to require
already downloaded files, or `--task 1` / `--task 2` to fetch one task. No submodule
is required.

This preserves every raw event and indexes every participant; it does not silently
filter keys or rewrite text. Data is CC BY-NC-SA-4.0 and is kept outside production
images. Indexing is not the same as replaying all recorded sessions: keyboard
layouts, mouse selections, unsupported characters and different undo grouping
still need explicit translation/accounting. The original GitHub collection UI
is [CambridgeALTA/keylog-pages](https://github.com/CambridgeALTA/keylog-pages).

## Accepted run: 2026-11-27

Seed `20261127` passed 2,000 distinct scenarios in disposable MAME instances:
1,000 with inline history and 1,000 with journal history. There were 31,485
edit/undo/redo operations (33,485 transitions including resets), checked against
GtkSourceView's buffers, plus independent guest/host cursor and file checks and
ten exact bitmap comparisons. The undo-all/redo-all property uses explicit
transaction boundaries and stays within the sixteen-level history bound.

Separate continuous-history stress prefixes passed 432 inline and 640 journal
cases, totaling 18,004 further transitions; these are prefix results, not
completed 2,000-case runs. Reintroducing the earlier cursor bug caused the
expected rejection; fast-check reduced it to type `a`, Left, type `a` in four
native trials. The fixed applet passed all three physical-key checkpoints.
The normal non-fuzz applet image remained byte-for-byte unchanged.

Both pinned KUPA-KEYS task files passed SHA-256 verification and indexing:
2,012 sessions and 11,000,211 logged events. These sessions are imported, not
all replayed. Raw evidence, source snapshots, reducer trials and the acceptance
manifest are under workspace `.research-work/markdown-betawise/fuzz-mixed-20261127/`;
imported raw sessions are under `.research-work/markdown-betawise/kupa-keys/data/`.

## Permanent regressions

Useful reduced failures belong in `regressions.json`, rather than a saved run
archive. It also indexes the existing physical-key cases in `check-cowriter.py`.
The reduced `a`, Left, `a` cursor failure is an explicit fixture; its expected
initial result is `aa` with the caret at source offset 1.

Run these small deterministic cases before broad random generation:

```sh
/usr/bin/python3 betawise/tests/mame/asneo/editor-fuzz/generate-regressions.py --output /tmp/editor-regressions
python3 betawise/tests/mame/asneo/check-editor-fuzz.py \
  --cases /tmp/editor-regressions/cases.json --output /tmp/editor-regressions-mame \
  --history journal --terminal --sdk-lib betawise/os3k/build/libos3k.a \
  --font-image betawise/fonts/build/BetaWiseTerminal-Medium/BetaWiseTerminal-Medium.OS3KApp
```

This path needs GtkSourceView/Python GI but no npm dependency or corpus download.
GtkSourceView regenerates the full intermediate undo/redo buffers, checked against
the explicit fixture expectations. `generate.cjs` retains its original seeded
random sequence semantics; these deterministic cases are a separate suite.

Historical output directories cited above have been removed. Keep failure inputs,
expected results, test/reducer code and pinned dependency/data manifests; generate
raw logs and captures during active validation. The maintained two-case suite
passed 23 native transitions and two exact screen comparisons with the current SDK.
