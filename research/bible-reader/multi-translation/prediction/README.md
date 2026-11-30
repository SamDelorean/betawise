# Prediction conditioned on another Bible translation

Retention update (2026-11-30): generated builds, caches and raw test diagnostics were retired after validation. Reports, compact results/provenance and reproduction sources remain; see the [cleanup and unchanged-production decision](../../cleanup-20261130.md). Generated paths below identify the original runs or outputs a rerun creates.
Only one study-level `results.json` is retained; repeat records and full build/validation diagnostics are generated under ignored `build/`.

Backend-only measurements for KJV to NKJV and ESV to NASB, 2026-11-30. No applet,
loading UI, saved session, firmware, or target performance changes. The source is
the same pinned corpus and exact native-byte mapping as the [delta study](../README.md).

Native follow-up: [compact rANS, packed tANS and predictive Huffman on Neo](ans/README.md)
counts all ready-to-use tables and measures 1,296 final native cases. Fast Huffman
remains the practical choice for these formatted pairs; compact ANS offers only
small data differences, and larger ANS tables buy roughly 1–2% decode speed.

## Findings

**Source-conditioned prediction improves on the original deltas, with most of
its benefit available using Huffman coding.** The best complete formatted
backends combine exact COPY runs with predictions for edit types and changed
tokens. Both pairs select a 32 KiB context-table budget; complete model tables
occupy about 74–75 KiB once global frequencies and all framing are included.

| Complete formatted pair | Original delta MiB | Predictive Huffman MiB | Predictive arithmetic MiB | Arithmetic saving vs independent |
|---|---|---|---|---|
| KJV + NKJV | 2.224 | 2.106 | 2.087 | 18.3% |
| ESV + NASB | 2.207 | 2.129 | 2.117 | 19.9% |

Compared with the original delta backend, arithmetic prediction saves another
**140.6 KiB for KJV/NKJV** and **93.0 KiB for ESV/NASB**, or **6.2%** and **4.1%**
of the complete pair. Looking at the addition alone, the second translation
costs **892.7 KiB for NKJV** and **846.4 KiB for NASB**, including its index and
its share of dictionary/mapping overhead. That is **34.9%** and **38.8%** less
than adding the independently encoded translation.

Arithmetic coding saves only **19.9 KiB** and **12.7 KiB** beyond the best
predictive Huffman results: less than 1% of either complete backend. The subsequent [native ANS/tANS comparison](ans/README.md) now measures that
tradeoff with full ROM lookup costs. The present host sweep did not test ANS;
its earlier arithmetic/Huffman table remains a historical measurement. These are storage results; there is no Neo timing or RAM
qualification for either implementation.

Prediction without COPY runs also works: the aligned mixed predictors are only
**8.1 KiB** and **12.2 KiB** larger than the best contextual edit predictors on
these full streams. Thus the improvement comes substantially from predicting
changed words, with a modest additional benefit from explicit exact-run copying.
Previous-target-token models alone give small improvements over production,
and adding a second history token does not help in this sweep. Source context
is the useful new information. The seeded DEFLATE control remains substantially
larger than the word predictors.

The body-only backends reach **1.969 MiB** and **1.989 MiB**. Removing headings
and typography, rebuilding both translations and their indices, and reselecting
the best models reduces the complete backends by **120.1 KiB** and **130.8 KiB**.
It helps, but does not explain most of the remaining storage cost. The large
independently stored base and separate search indices dilute gains in the target
payload when expressed as a percentage of the complete pair.

The measured gain supports a contextual edit predictor, but does not establish
how far a better learned phrase model, improved alignment, or model sharing
across more translations could go. The original six-by-six delta matrix remains
a measurement of that codec; these predictor results cover only the two requested
directions and do not replace its larger-bundle calculations.

Prior work: [native rANS results and applicability](../../ans-precedent.md) records
the 50.93 ms versus 95.43 ms Psalm 119 comparison and its table-storage tradeoff.

## Models and controls

The sweep measures seven statistical families, plus two DEFLATE controls and the
matched production phrase/Huffman delta baseline:

* Token frequency only, previous target token, and previous two target tokens.
* Aligned source prediction: source token and current edit type predict whether
  the target is identical and, on a miss, predict its spelling ID.
* Aligned mixed prediction: adds the previous decoded target token and adjacent
  source tokens to the candidate contexts.
* Contextual edit prediction: copies exact matching runs, then uses the mixed
  source/target contexts for substitution/insertion words and edit operations.
* Global edit control: the same edit representation without context tables.

The target-only families encode all target tokens directly. Both aligned families
encode every target word, including identical words: there is no COPY-run shortcut.
A match flag selects the current source spelling; otherwise a literal is predicted.
Contextual/global edit families instead retain COPY runs. All families reset at
chapter boundaries and remain independently chapter-seekable.

Tokens retain leading-space spelling variants, punctuation, verse separators and,
in full runs, atomic formatting controls. Order one/two means previous tokens,
not previous normalized linguistic words.

The models are static corpus-trained frequency tables. There is no neural model,
external vocabulary, semantic oracle, network access, or inference in validation.
A context contains up to 128 likely outcomes and an escape to global frequencies.
More specific contexts take precedence; escape goes to the global distribution.
Context candidates are scored against global expected bit cost, charged their
serialized bytes, and greedily fitted to 0/32/64/128 KiB context budgets. Base
frequency tables and other model framing are additional and counted in full.
Selection is approximate: overlapping contexts are not jointly optimized, and
there is no exclusion at escape. These measurements are not a conditional-entropy
bound or a test of all possible prediction models.

Each distribution is tested with canonical Huffman and 32-bit integer arithmetic
coding. Both store the same quantized 16-bit frequencies, so their model bytes
are identical at a fixed budget. Huffman permits zero bits for a singleton
context with no escape. Huffman code lengths could be stored more compactly
than these frequency tables, but that alternative is not measured here.

## Alignment and exact output

Alignment uses the delta study's deterministic, verse-anchored token matching.
Within unmatched spans, source and target tokens are paired positionally as
substitutions; remaining tokens are deleted or inserted. Consecutive operations
of one type are merged. This is a practical alignment, not a learned linguistic
or minimum-bit alignment.

The operation type, run length and all literal choices are entropy-coded into
the archive. The decoder's source cursor changes only through those stored
operations. It never receives a free word-alignment map. Features use only the
current/adjacent source tokens, already decoded target history, and known edit
state. Every source spelling and formatting control is preserved exactly.

The separate decoder process receives only the saved model/archive and source
chapter IDs, which are reproducible from the already-counted base translation.
It does not receive the target, encoder input plans or training statistics.
Every chapter is decoded independently in reverse order, compared with the
expected ID stream, then mapped through the shared spellings and checked against
exact native-byte chapter SHA-256 values. Source, expected and decoded diagnostic
files, models, payloads, input fingerprints and hashes are retained under `build/`.

## Body text versus formatted text

Full runs retain the current source headings and combined style/layout control
terminals, including the delta study's research-only empty-verse correction.
Body runs remove headings and formatting but preserve all body wording, case,
punctuation, native quotes, explicit verse slots and newline separators.

Each body translation has a newly built production phrase/Huffman container,
its own Full search index, pruning summaries and verse counts. Both views have
matched shared-dictionary and original run-delta baselines. Full-minus-body cost
is a diagnostic difference between complete re-encoded corpora, not a separately
encoded formatting sidecar or an additive decomposition of entropy.

## Storage accounting and runtime limits

Complete backend totals retain the base translation, shared front dictionary,
both local dictionary-ID maps, both independent search indices, both spelling
caches and book/verse metadata. For prediction, the target's old direct Huffman
model, phrase rules, phrase-pruning table, payload and 16-byte chapter records are
replaced by the actual saved predictor archive. It has a 64-byte header, all
model tables, 20-byte chapter records and independently padded payloads. Records
include operation/word counts and the original native-capacity/raw-length bounds.
Thus no original target payload or uncounted alignment sidecar is needed.

DEFLATE controls compress exact native bytes per chapter, either unseeded or
seeded with the last 32,768 bytes of the corresponding source chapter. They retain
the same shared dictionary/search/cache resources for consistent lookup costs;
their target grammar and phrase-pruning data are unnecessary. They use a 64-byte
header, 16-byte records and raw DEFLATE streams. The decoder reconstructs the
same seed from the counted base. They are compression controls, not qualified Neo
decoders; zlib's window/working storage is not a target RAM measurement.

Arithmetic decoding uses 64-bit intermediate operations. The host Huffman decoder
constructs tables in memory from the stored frequencies. Neither host allocation
nor execution speed is a Neo implementation measurement. Source decoding,
additional model lookup work and changes to search/pruning still need target
qualification before selecting a backend for UI work.

## Validation

All **188 measured archives** passed hash and exact reconstruction checks:
**176 prediction archives / 209,264 independently decoded chapters**,
**8 DEFLATE archives / 9,512 chapter round-trips**, and
**4 run-delta archives / 4,756 chapter round-trips**. Four new body-only production
containers were verified by the production builder. The full delta controls
reproduce the earlier artifacts byte-for-byte, including their original hashes.

The predictor has **28 regression cases** covering empty streams, copy runs,
substitutions, insertions, deletions, deterministic contexts, both coders and
zero/nonzero model budgets. Each of the four winning predictors was independently
retrained and re-encoded into a new archive and produced the exact same SHA-256.
The saved shared front dictionaries were decoded independently before checking
native chapter hashes during validation. [results.json](results.json) retains validation counts, environment and the best candidate per family/coder needed for the report tables. Full budget sweeps and per-artifact hashes are regenerated under ignored `build/`.

## Reproduce

From the workspace root:

```sh
python3 betawise/research/bible-reader/multi-translation/prediction/measure.py --compile --test --prepare
python3 betawise/research/bible-reader/multi-translation/prediction/measure.py --pair KJV-NKJV --view full
python3 betawise/research/bible-reader/multi-translation/prediction/measure.py --pair KJV-NKJV --view body
python3 betawise/research/bible-reader/multi-translation/prediction/measure.py --pair ESV-NASB --view full
python3 betawise/research/bible-reader/multi-translation/prediction/measure.py --pair ESV-NASB --view body
python3 betawise/research/bible-reader/multi-translation/prediction/verify.py
python3 betawise/research/bible-reader/multi-translation/prediction/summarize.py
```

The four pair/view jobs may run independently in parallel after preparation.
Matching fingerprints resume completed candidates; a fresh `build/` directory
reruns the entire sweep. The C++ codec reuses the prior arithmetic primitive in
`context_codec.cpp`; the new causal prediction, model serialization and Huffman
paths have their own regression and saved-archive decoding checks.

## Complete measured backends

Sizes are KiB (1,024 bytes), including the base, all stored prediction/alignment
resources, and separate Full search indices. Each family selects its smallest
measured Huffman/arithmetic and context-budget variant.

### All production headings and formatting retained

| Backend | KJV-NKJV | ESV-NASB |
|---|---|---|
| Independent production codec | 2,615.7 | 2,704.1 |
| Shared dictionary only | 2,601.8 | 2,672.0 |
| Token frequency only | 2,792.0 | 2,847.1 |
| Previous target token | 2,583.8 | 2,653.0 |
| Previous two target tokens | 2,590.9 | 2,660.3 |
| Aligned source predictor | 2,159.3 | 2,185.5 |
| Aligned source plus target context | 2,144.9 | 2,179.5 |
| Global edit model control | 2,273.9 | 2,240.4 |
| Contextual edit predictor | 2,136.8 | 2,167.3 |
| Unseeded DEFLATE | 3,362.2 | 3,418.9 |
| Source-seeded DEFLATE | 2,612.0 | 2,545.3 |
| Original run Huffman delta | 2,277.4 | 2,260.2 |

### Body text only diagnostic

| Backend | KJV-NKJV | ESV-NASB |
|---|---|---|
| Independent production codec | 2,518.1 | 2,564.6 |
| Shared dictionary only | 2,502.9 | 2,535.4 |
| Token frequency only | 2,647.5 | 2,675.8 |
| Previous target token | 2,482.7 | 2,514.1 |
| Previous two target tokens | 2,495.6 | 2,526.2 |
| Aligned source predictor | 2,016.7 | 2,049.8 |
| Aligned source plus target context | 2,021.6 | 2,049.7 |
| Global edit model control | 2,129.5 | 2,094.8 |
| Contextual edit predictor | 2,020.1 | 2,036.5 |
| Unseeded DEFLATE | 3,199.6 | 3,231.6 |
| Source-seeded DEFLATE | 2,414.4 | 2,368.1 |
| Original run Huffman delta | 2,155.2 | 2,119.1 |

### Best prediction model accounting

| Case | Family | Coder | Context bytes KiB | All model KiB | Payload KiB | Complete KiB | Saved vs delta | Saved vs independent |
|---|---|---|---|---|---|---|---|---|
| KJV-NKJV-full | edit-mixed | arithmetic | 32.0 | 75.1 | 445.7 | 2,136.8 | 6.2% | 18.3% |
| KJV-NKJV-body | aligned-source | arithmetic | 27.0 | 66.7 | 360.0 | 2,016.7 | 6.4% | 19.9% |
| ESV-NASB-full | edit-mixed | arithmetic | 32.0 | 74.0 | 402.2 | 2,167.3 | 4.1% | 19.9% |
| ESV-NASB-body | edit-mixed | arithmetic | 32.0 | 69.5 | 353.4 | 2,036.5 | 3.9% | 20.6% |

### Best Huffman versus arithmetic predictions

| Case | Coder | Family | Model KiB | Payload KiB | Complete KiB |
|---|---|---|---|---|---|
| KJV-NKJV-full | huffman | edit-mixed | 75.1 | 465.6 | 2,156.6 |
| KJV-NKJV-full | arithmetic | edit-mixed | 75.1 | 445.7 | 2,136.8 |
| KJV-NKJV-body | huffman | edit-mixed | 71.5 | 378.1 | 2,039.7 |
| KJV-NKJV-body | arithmetic | aligned-source | 66.7 | 360.0 | 2,016.7 |
| ESV-NASB-full | huffman | edit-mixed | 74.0 | 414.9 | 2,180.0 |
| ESV-NASB-full | arithmetic | edit-mixed | 74.0 | 402.2 | 2,167.3 |
| ESV-NASB-body | huffman | edit-mixed | 69.5 | 365.7 | 2,048.9 |
| ESV-NASB-body | arithmetic | edit-mixed | 69.5 | 353.4 | 2,036.5 |

### Incremental cost of adding the second translation

| Case | Independent addition | Delta addition | Prediction addition | Both search indices |
|---|---|---|---|---|
| KJV-NKJV-full | 1,371.6 | 1,033.3 | 892.7 | 510.1 |
| KJV-NKJV-body | 1,279.4 | 916.5 | 778.0 | 501.5 |
| ESV-NASB-full | 1,383.2 | 939.4 | 846.4 | 537.5 |
| ESV-NASB-body | 1,305.5 | 860.1 | 777.4 | 524.3 |
