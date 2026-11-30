# Multiple translations in one BibleWise backend

Retention update (2026-11-30): generated builds, caches and raw test diagnostics were retired after validation. Reports, compact results/provenance and reproduction sources remain; see the [cleanup and unchanged-production decision](../cleanup-20261130.md). Generated paths below identify the original runs or outputs a rerun creates.
Only one study-level `results.json` is retained; repeat records and full build/validation diagnostics are generated under ignored `build/`.

Host-only storage research, 2026-11-30. No applet, loading UI, dual view or target
performance changes. Measurements use the six pinned translations already in
BibleWise's `upstream` submodule, commit
`93ff30bbb530c53cd2ab26e42ee555d3938ded14`.

Follow-up: [source-conditioned prediction measurements](prediction/README.md)
compare both pairs with word-context models, predictive edits and source-seeded
DEFLATE. Predictive Huffman reaches 2.106 MiB for KJV/NKJV and 2.129 MiB for
ESV/NASB; arithmetic improves those to 2.087 and 2.117 MiB. The tables below retain
the original delta measurements.

## Findings and next step

**There is a useful benefit for selected pairs, especially KJV/NKJV and
ESV/NASB.** With KJV encoded directly, KJV + NKJV costs **2.22 MiB**, down
**12.9%** from independent backends; KJV + ESV costs **2.27 MiB**, down **9.2%**.
KJV + NIV and KJV + CSB save only **2.4%** and **3.2%**. These include both Full
search indices and all current source formatting/headings.

Dictionary sharing alone saves only **0.5%** for KJV/NKJV with the measured maps.
Even an imaginary zero-byte mapping would save only **2.1%** for dictionary
replacement alone with the existing phrase/Huffman models. The substantial gain
comes from encoding unchanged runs once, rather than dictionary deduplication.

All **30 directions** favor **pure run-length/Huffman deltas**: directly Huffman
code copy/delete lengths, phrase-code the inserted literals, and remove the
unused target direct Huffman model. This beats separately Huffman-coded varint
length bytes and the hybrid chapter fallback in every measured direction. It
supports pursuing the proposed RLE approach without requiring arithmetic coding.
It does not establish an optimal codec; jointly trained grammars, revised
Huffman alphabets and bit-cost-aware alignment remain unmeasured.

The smallest pair is **ESV + NASB at 2.21 MiB**, saving **16.4%**. KJV + NKJV + ESV
costs **3.24 MiB with KJV as encoding base**, or **3.12 MiB with NKJV as base**,
versus **3.84 MiB** independently. The smallest three-translation subset is
NKJV + ESV + NASB at **3.11 MiB**, saving **21.9%**. Encoding base means the
translation stored directly, not a required initial reading selection; making
KJV depend on another base would need a loading-time assessment.

A two- or three-translation backend prototype is justified before any dual-view
work. Prefer KJV/NKJV if KJV must decode independently; ESV/NASB is another strong
pair. Measure target decode/search time and RAM before committing the UI:
COPY/SKIP processing requires decoding the base token stream, dictionary mapping
adds lookup work, and current phrase-pruning search paths need delta-aware
handling. Retained search data does not prove unchanged search speed.

The smallest measured four-translation backend is **4,113 KiB**, already larger
than a complete 4 MiB chip, before firmware or reader code. Every pair exceeds
2 MiB. Thus these measured Full-index backends target a two- or three-translation
configuration on sufficiently available 4 MiB hardware; four through six do not
fit. The SDK documents recognized 2/4 MiB flash sizes in
[`os3k.h`](../../../os3k/os3k.h); actual free applet space still determines fit.
All six reach **6.07 MiB** with ESV as base, saving **22.6%**, or **6.73 MiB** with
KJV as base, saving **14.2%**.

## Reproduce

From the workspace root:

```sh
python3 betawise/research/bible-reader/multi-translation/measure.py
python3 betawise/research/bible-reader/multi-translation/verify-results.py
python3 betawise/research/bible-reader/multi-translation/summarize.py
```

The script imports the current production codec and index builders. Use a new
`--output /tmp/bible-multi-clean` directory for a run without caches; matching
input fingerprints allow interrupted runs to resume from validated pair results.
It writes
machine-readable measurements to `results.json` and retains containers, search
indices, source/token caches and Huffman delta streams under ignored `build/`.
No network, emulator, screenshots or inference is involved. After measurement,
run `summarize.py` to regenerate the Markdown tables and `verify-results.py` to
check saved artifact hashes, serialized models and all bundle ledgers. Pass the
same `--output` directory to the verifier when using a custom artifact directory.
Source and generated container SHA-256 values are recorded. The report below is backend bytes, not
complete applet bytes, flash installation overhead or RAM requirements.

## What is counted

The independent baseline includes each translation's complete HUF04 container,
Full search index, grammar pruning summaries and verse-count table. The container
already includes source headings and inline formatting, front dictionary,
phrase rules, canonical Huffman model, chapter records, metadata and frequent-word
cache. Each translation retains its own search index, metadata and verse counts.
Generated C book-name/navigation declarations and executable code are excluded.
No footnotes or interlinear data are added.

The shared-dictionary backend replaces the individual front dictionaries with one
union dictionary. A local-to-shared terminal mapping for every dictionary entry in every
translation preserves existing local grammar, Huffman, search and cache IDs.
Mappings choose the smaller of fixed 16-bit IDs or seekable blocks of 16 IDs:
a 32-bit block offset, an absolute 16-bit first ID, then zigzag ULEB128 ID gaps.
Every serialized mapping is decoded and checked against the original IDs.
Dictionary lookup may therefore require decoding up to 15 mapping gaps before
front-dictionary reconstruction; this tradeoff has not been timed on Neo. This avoids assuming that several independent 14-bit search vocabularies
can simply become one 14-bit vocabulary. All union terminal IDs are checked to fit
16 bits. The dictionary and mapping cost is counted even for a delta-only target.
There is no shared-grammar retraining in these measurements.

Deltas compare exact token sequences, including spaces, punctuation, headings
and formatting controls. Matching is anchored to canonical verse slots (newline
separators), using deterministic `SequenceMatcher` with `autojunk=False` within
each corresponding slot; neighboring operations of the same kind are coalesced.
Extra final verses and trailing headings are retained. Chapter-wide matching is
available with `--alignment chapter`; the initial KJV/NKJV pilot is retained in
the `chapter_alignment_pilot` section of [results.json](results.json). COPY advances through unchanged base tokens, SKIP drops base
tokens, and literals emit target tokens. Insertions, deletions and arbitrary-length
replacements are supported. Literal runs use the target's existing phrase grammar.
The alignment is a practical heuristic, not a minimum-bit edit optimizer; reverse
directions invert the same alignment so direction comparisons share matching runs.

Two integer/Huffman designs are measured:

* **runs**: each `(COPY, length)` or `(SKIP, length)` is a Huffman symbol;
  target literal/phrase IDs are another symbol kind. This is run-length coding
  of sameness and deletion, followed by ordinary canonical Huffman coding.
* **varint**: COPY/SKIP are Huffman symbols followed by separately Huffman-coded
  unsigned LEB128 length bytes. Literal/phrase IDs are Huffman symbols as above.

Each model serializes its symbol count, kind/varint-operand descriptors and one-byte
canonical code lengths. No arithmetic coding is used. Models are per target/base
pair, with independently byte-padded chapter streams. They use the existing
bitwise canonical decoder in the host experiment; no extra fast lookup is assumed.
The production phrase tables remain charged in full; the direct target Huffman
model is retained only in the hybrid candidate, as described below.

Both **hybrid** and **pure delta** layouts are costed from the serialized streams.
Hybrid chooses the smaller direct or delta payload per target chapter, retaining
its direct Huffman model and adding one mode bit per chapter. Both layouts reuse
the existing 16-byte chapter records: offset, encoded bytes and symbol count can
refer to either kind of stream, and native capacity/raw-length bounds remain.
Pure delta encodes every target chapter as a delta and removes the unused target
direct Huffman model and the mode bitmap. Both retain the target phrase grammar,
search resources, dictionary mapping and frequent-word cache. No duplicate delta
chapter index or unused direct target payload is charged.

The independent and shared-only backends are also candidates: delta savings must
recover their complete model overhead before being selected. These are exact
serialized component sizes with a specified storage ledger, not installed applet
measurements; the combined target container/decoder has not been implemented.

For three through six translations, the experiment enumerates every subset and
tries each translation as the common base. Each other translation independently
chooses shared-direct, pure delta or hybrid delta from that base. These are **star** layouts;
no delta chains, cycles or speculative minimum-spanning-tree decoding are counted.
Only dictionary/mapping storage changes with subset membership, so the measured
pairwise delta increments can be reused exactly in those totals.

## Exact reconstruction and source edge case

Validation passed for **7,134 independent chapters**, **71,340 delta chapter
round-trips**, **60 saved artifact hashes**, **240 chapter decodes using models
parsed back from disk**, and **57 bundle ledgers**. Detailed verification output
is summarized in `results.json`; full verification diagnostics are generated in ignored `build/verification.json`.

The production builder verifies Huffman decode, phrase expansion and native bytes
for all independent chapters. For every pair direction and both delta models,
the research code verifies COPY/SKIP/literal reconstruction, packs and unpacks the
Huffman stream, then interprets the decoded commands and compares exact native
chapter bytes. Unknown or changed text is not accepted.

The current production `inline_formatting` fails its searchable-source equality
check on ESV's empty verse slots (first encountered in Matthew 12). The local
research adapter preserves newline gaps according to the canonical verse numbers,
including leading/trailing empty slots, and runs the same exact source assertion.
It does not change production code. Thus modern-translation baselines here use
this corrected research token stream; they are not claimed to be byte-identical
to old generated applets. KJV/NKJV use the same token representation as production.

## Measured backend costs

All sizes below are KiB (1,024 bytes). Diagonal cells are one translation;
off-diagonal cells are the combined pair. Row = primary/base, column = added
translation. Each pair selects the smallest independent, shared-direct, pure delta or hybrid delta backend.

| Base / added | KJV | NKJV | ESV | NIV | NASB | CSB |
|---|---|---|---|---|---|---|
| KJV | 1,244.1 | 2,277.4 | 2,329.0 | 2,530.9 | 2,407.1 | 2,523.9 |
| NKJV | 2,288.9 | 1,371.6 | 2,300.8 | 2,511.9 | 2,324.6 | 2,501.7 |
| ESV | 2,331.7 | 2,298.4 | 1,320.9 | 2,370.9 | 2,260.2 | 2,367.4 |
| NIV | 2,538.1 | 2,518.4 | 2,375.9 | 1,347.9 | 2,493.5 | 2,386.4 |
| NASB | 2,414.4 | 2,327.3 | 2,265.1 | 2,489.2 | 1,383.2 | 2,459.0 |
| CSB | 2,529.9 | 2,503.6 | 2,369.6 | 2,382.0 | 2,459.9 | 1,363.5 |

Savings against two independent production-style backends:

| Base / added | KJV | NKJV | ESV | NIV | NASB | CSB |
|---|---|---|---|---|---|---|
| KJV | — | 12.9% | 9.2% | 2.4% | 8.4% | 3.2% |
| NKJV | 12.5% | — | 14.5% | 7.6% | 15.6% | 8.5% |
| ESV | 9.1% | 14.6% | — | 11.2% | 16.4% | 11.8% |
| NIV | 2.1% | 7.4% | 11.0% | — | 8.7% | 12.0% |
| NASB | 8.1% | 15.5% | 16.2% | 8.9% | — | 10.5% |
| CSB | 3.0% | 8.5% | 11.7% | 12.1% | 10.4% | — |

### Independent baselines

| Translation | Text container | Search | Pruning and verses | Total |
|---|---|---|---|---|
| KJV | 988.3 | 247.4 | 8.3 | 1,244.1 |
| NKJV | 1,100.6 | 262.7 | 8.3 | 1,371.6 |
| ESV | 1,049.2 | 263.4 | 8.3 | 1,320.9 |
| NIV | 1,062.1 | 277.5 | 8.3 | 1,347.9 |
| NASB | 1,100.8 | 274.0 | 8.3 | 1,383.2 |
| CSB | 1,070.7 | 284.5 | 8.3 | 1,363.5 |

### KJV as the primary translation

| Added | Independent pair | Shared dictionary | Run Huffman delta | Varint Huffman delta | Added cost over KJV |
|---|---|---|---|---|---|
| NKJV | 2,615.7 | 2,601.8 | 2,277.4 | 2,406.7 | 1,033.3 |
| ESV | 2,565.0 | 2,553.5 | 2,329.0 | 2,459.1 | 1,084.9 |
| NIV | 2,592.0 | 2,586.1 | 2,530.9 | 2,654.2 | 1,286.8 |
| NASB | 2,627.3 | 2,615.6 | 2,407.1 | 2,544.5 | 1,163.0 |
| CSB | 2,607.6 | 2,600.2 | 2,523.9 | 2,663.5 | 1,279.8 |

### Best subset at each bundle size

| Count | Translations | Base | Independent | Shared dictionary | Best backend | Saved |
|---|---|---|---|---|---|---|
| 2 | ESV, NASB | ESV | 2,704.1 | 2,672.0 | 2,260.2 | 16.4% |
| 3 | NKJV, ESV, NASB | NASB | 4,075.6 | 3,987.1 | 3,181.5 | 21.9% |
| 4 | KJV, NKJV, ESV, NASB | NKJV | 5,319.7 | 5,191.3 | 4,113.0 | 22.7% |
| 5 | KJV, NKJV, ESV, NASB, CSB | ESV | 6,683.2 | 6,491.7 | 5,204.5 | 22.1% |
| 6 | KJV, NKJV, ESV, NIV, NASB, CSB | ESV | 8,031.1 | 7,776.5 | 6,218.4 | 22.6% |

### Growing a bundle with KJV fixed as primary

| Translations | KJV base backend | Added over KJV | Saved vs independent |
|---|---|---|---|
| KJV, NKJV | 2,277.4 | 1,033.3 | 12.9% |
| KJV, NKJV, ESV | 3,321.5 | 2,077.4 | 15.6% |
| KJV, NKJV, ESV, NASB | 4,433.9 | 3,189.8 | 16.7% |
| KJV, NKJV, ESV, NASB, CSB | 5,657.9 | 4,413.8 | 15.3% |
| KJV, NKJV, ESV, NASB, CSB, NIV | 6,887.5 | 5,643.4 | 14.2% |

Every subset and direction, both delta candidates, model/record overheads,
fallback chapter counts and source/artifact hashes are in [results.json](results.json).
