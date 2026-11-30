# Recorded editing corpus

Source: [josephg/editing-traces](https://github.com/josephg/editing-traces), commit
`762fa6c51605c88a05ebe5c4b9d4540caca30b97`,
`sequential_traces/automerge-paper.json.gz`. Upstream describes this as the
character-by-character recording of writing the Automerge paper, copied from
Martin Kleppmann's automerge-perf repository. It contains positioned edits,
not physical keyboard events or intermediate buffer snapshots. Do not describe
our generated key sequences as the author's original physical keystrokes.

`prepare-editing-corpus.py` validates **every** upstream patch and the final
buffer before selecting a contiguous window. It records the compressed source
SHA-256, upstream commit, window offset, and original patches. No text is
rewritten or filtered. The selected corpus is ASCII; general Unicode and
unsupported Neo characters require explicit handling before adding other traces.

`browser-editing-corpus.cjs` replays the window in a real Chromium textarea via
CDP. It uses ArrowLeft/Right, Backspace and Enter keyboard events, and
`Input.insertText` (the browser's IME text-entry path) for literal characters.
It does not assign textarea.value or selection positions. A nonempty window
seed is inserted through the same browser editing engine. After each recorded
patch it reads the browser buffer and selection, checks against the upstream
splice semantics, and saves the buffer and generated AlphaWord keys. This is
an independent native editing engine, not a second hand-written buffer model.
It does not test physical browser letter-key layout handling or reproduce the
original user's undo grouping, timing, paste, or command intent.

AlphaWord receives physical emulated keys: literal characters use the Neo US
layout, LF maps to Enter/CR, arrows move by characters, and deletes are
Backspaces from the deletion's right edge. This avoids assuming PC Home/End
semantics (AlphaWord Home/End mean document boundaries). Window seeds use native
file insertion and End to establish the starting caret. Unsupported characters
fail generation rather than being silently replaced.

`check-cowriter.py --corpus replay.json` builds with `PLAIN=1`, disabling
Markdown formatting, automatic lists, and smart punctuation, while retaining
history and selection replacement. Default applet builds remain `PLAIN=0`.
Both journal and inline history can replay the same fixture. At every checkpoint
we independently decode and compare the **entire** file and source caret;
verify gap bounds, the retained A7 sentinel, history source counts and inline
boundary identities; and capture native cursor geometry and cursor-free LCD
RAM three times through the existing harness. Short initial states also have
exact complete-screen bitmap assertions using the reviewed BDF font profile.
Longer states have buffer/caret assertions and preserved LCD diagnostics,
not assertions about complete viewport pixels.

Reproduce from the workspace root (Node's `ws` package and Chromium required):

```sh
git clone https://github.com/josephg/editing-traces .research-work/editing-traces
python3 betawise/tests/mame/asneo/prepare-editing-corpus.py \
  --repo .research-work/editing-traces --output /tmp/editor-corpus --count 100
node betawise/tests/mame/asneo/browser-editing-corpus.cjs /tmp/editor-corpus
python3 betawise/tests/mame/asneo/check-cowriter.py \
  --output /tmp/editor-corpus-journal --history journal \
  --corpus /tmp/editor-corpus/replay.json
```

Repeat the last command with another output directory and `--history inline`.
Use `--start 492 --count 80` in a separate corpus directory to exercise the first
recorded cursor repositioning. Output directories must not already exist.
The runner uses disposable firmware/RAM, never the user's interactive MAME state.

## Accepted run, 2026-11-27

Artifacts: `.research-work/markdown-betawise/corpus-20261127` and
`corpus-window-20261127`. The prefix covers patches 0–99 (one recorded deletion);
the second window covers patches 492–571 (90 generated arrow presses), with an
exact 466-character seed. Chromium verified all 180 selected patches. Journal
and inline each passed 181 checkpoints, including the window seed, with 35 exact
screen comparisons each. Native AlphaWord with the companion disabled passed
all 81 seeded-window checkpoints. The default Markdown build passed its existing
8-checkpoint/7-bitmap regression. Total: 451 MAME checkpoints and 77 exact bitmap
comparisons. The full upstream trace was validated against its supplied final
buffer on the host; only these two windows were replayed in Chromium/MAME.
No undo/redo key commands are inferred from the recorded deletions.

`corpus-20261127/acceptance.json` enumerates accepted runs. Each run retains
original source snapshots, generated replay JSON, raw files, editor RAM, LCD RAM,
cursor descriptors, logs, and assertions. Earlier failed runner experiments are
retained separately and are not counted as accepted runs.

## Better source for actual keys: KUPA-KEYS

The [KUPA-KEYS dataset](https://huggingface.co/datasets/ALTACambridge/KUPA-KEYS)
records actual key-down/up events, modifier flags, repeat flags, selection
endpoints and periodic full textarea snapshots. These are richer than the
positioned patches used above. Revision inspected:
`fa80c93fd9b9270e8b2bff473d7ce7a41478b0f0`, TASK-2 essay logs.

Actual undo **and** redo are confirmed in participant
`R_1rq7G0GgGdoyaGA`: six Ctrl+Z key-down events and one Ctrl+Y. The redo at
93,237 ms has a full capture (161 characters) and moves the caret from 144 to
161. Its preceding sequence contains four consecutive undo shortcuts. The
participant's extracted CSV and shortcut summary are preserved in workspace
`.research-work/markdown-betawise/kupa-keys/undo-redo-session.csv` and
`undo-redo-confirmed.json`; `extract-undo-redo.py` reproduces the extraction.
This is evidence of recorded usage, not yet an AlphaWord acceptance test.
A shortcut need not change visible characters (one undo has unchanged caret),
and browser undo grouping must be reproduced or explicitly accounted for when
comparing with CoWriter's transaction grouping. Do not infer buffer contents
solely from cursor changes; use the full captures and independent browser replay.

## Seeded property testing

See [the differential fuzz runner](../../tests/mame/asneo/editor-fuzz/README.md) for fast-check generation, the native GtkSourceView oracle, real 68k replay, mutation controls, reduction and pinned KUPA-KEYS imports. These replace the earlier small splice sample as the main plain-editing stress coverage.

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

## Native Find/Replace is a separate coverage gap

The fuzz operation named replacement is selection replacement (typing over a
selected source range), not AlphaWord's modal Find/Replace command. Current
`History.inc:h_event` recognizes character insertion, deletion, cut and paste;
it does not wrap the native Find/Replace scan/controller in an undo transaction.
Consequently the existing passes do not establish undo safety for native
Find/Replace, nor whether that scanner excludes inline retained deletions and
opaque journal payloads. The native character-stream scanner must be tested
with matching words in visible text, retained deleted text and redo history,
and with matches crossing history/style record boundaries, before claiming
support. Native changes outside the wrapper can invalidate persisted source
counts and transaction positions even when hidden text is skipped correctly.

The native-command coverage gap is now guarded in 0.2d: [Find/Replace investigation and Find regressions](FIND-REPLACE.md). The modal replacement command remains disabled, rather than claimed undoable.
