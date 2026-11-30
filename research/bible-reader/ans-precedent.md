# Prior native rANS results and predictive translation coding

Recovered research references, 2026-11-30. These are the 2026-11-23/24 measurements,
not new ANS results on the multi-translation predictor. No historical emulator
procedure was rerun and no production code changed.

Follow-up completed: [compact predictive rANS/tANS versus Huffman](multi-translation/prediction/ans/README.md)
now counts the native-ready models/tables and measures the two translation pairs.
The older speed ratio below remains scoped to its original single-model decoder.

## Retained evidence

The original reports, code, model sizes, raw output and native timing records
were recovered from these local-only workspace paths (outside this repository):

* ANS book benchmark: `.research-work/ans-book-bench/README.md`.
* Dictionary and statistical-model matrix: `.research-work/ans-model-bench/README.md`.
* Specialized native decoder: `.research-work/ans-book-bench/bench.c`.
* Full-corpus native results: `.research-work/ans-book-bench/neo02-full/results.json`.

The tested implementation was **byte-renormalized rANS with native 16×16-to-32
`MULU.W`**. The original report explicitly does not claim a native tANS/FSE timing.
The specialized loop has no software 32-bit multiply/divide. Its 16-bit frequency
and high-state operands fit the 68000 instruction under its normalization bounds.

## What was measured

| Same expanded word/phrase spans, Psalm 119 | Native decode time |
|---|---:|
| Optimized Huffman | 95.43 ms |
| Specialized rANS16 | 50.93 ms |

This is a **1.87× speedup** for those implementations. Timings exclude rendering,
file management and search. Both use expanded immutable spelling spans; these
are not current compact-dictionary production reader timings. The rANS full run
reconstructed all 1,189 KJV chapters byte-for-byte. Its Psalm 119 record is
0.050930762 seconds for 12,992 bytes.

The speed came with ROM costs: the direct slot-to-symbol table uses **128 KiB**,
and KJV frequency/start parameters another **65,168 bytes**. The same symbol
stream's Huffman payload was **866,072 bytes**, versus **876,131 bytes** for
rANS16. Its ideal zero-order entropy advantage over Huffman was only about
2,093 bytes, so normalization and chapter restarts outweighed it. The report's
conservative expanded-span fast-resource estimates were 1,202,784 bytes for
Huffman and 1,297,887 for rANS16. Those estimates retain legacy structures;
they are not integrated applet sizes.

The later generic model matrix measured the existing-vocabulary rANS16 at
**75.04 ms**, versus **51.97 ms** for fixed 14-bit IDs. Its driver includes dynamic
codec/context/precision branches; the 75.04 ms result does not replace or negate
the earlier specialized 50.93 ms measurement. Cross-driver timings are not an
isolated algorithm comparison. Lower-precision rANS14/15 and small context sets
were measured there; expanded lookup tables often outweighed payload savings.

## Applicability to the new predictors

**rANS is a relevant third entropy coder for the existing causal predictor.**
The new [predictive edit models](multi-translation/prediction/README.md) choose a
distribution using source tokens and already decoded target history. That
choice is available during forward decoding with rANS too. The encoder can
first record the forward decisions and distributions, then encode them in
reverse within each chapter. Source text and reader output remain forward.
This follows the model-switching and reverse-encoding API in
[the primary rANS reference](https://github.com/rygorous/ryg_rans/blob/master/rans_byte.h).

The old flat table layout cannot simply be copied once per new context: a
128 KiB table for every sparse predictor would overwhelm the measured savings.
A useful measurement should compare compact cumulative-search lookup,
small/lower-precision context tables and a hybrid with a larger shared fallback
lookup. Binary match decisions can select their interval by comparison, and
single-outcome contexts can bypass coding altogether. All normalization,
lookup structures and restart states must be charged to the new resources.
These are proposed layouts, not tested speed or size results.

The previous prediction sweep compared only Huffman and a 64-bit-intermediate
arithmetic implementation. Its 13–20 KiB arithmetic advantage over Huffman is
not a reason to exclude rANS: rANS may offer a useful speed/size combination
with the same predictor. Quantization and lookup cost mean its size should be
measured rather than assumed equal to arithmetic. Its new context-selection
cost also means the old 1.87× speedup cannot be carried over unchanged.

**Revised next step:** include a native-multiply rANS variant in the existing
predictor size/round-trip sweep, then time the best complete table layout
against predictive Huffman on Neo. tANS/FSE remains a separate unmeasured
implementation candidate. No new ANS benchmark was performed in this recovery.
