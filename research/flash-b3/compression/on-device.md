# Stack-only on-device archive compression

File Manager stores contiguous raw or DEFLATE payloads and accepts gzip
imports. The historical codec comparisons below precede the current
[archive implementation](../archive-record-v0.md).

## Result and scope

The prototypes compare raw storage, run-length encoding, three generic LZSS
configurations, canonical Huffman coding, and a small-index standard LZ4 block
encoder. All codec state is automatic stack storage: **no heap, writable static
state, or persistent applet RAM allocation**. The original file already resides
in RAM and is read in place. No file-sized compressed-output buffer is required
by the codec interface.

The expanded prose corpus favors Huffman in stored size and, on the five new
excerpts, slightly in encoding speed. LZSS still produces smaller C-source
records, uses less encoder workspace and decodes the new prose about 2.2 times
faster. Per-record selection can evaluate candidates sequentially using the
same transient stack budget. RLE and LZ4 remain useful for run-heavy data.
A Huffman-aware sizing pass can count exact bits from frequencies without
emitting the full bit stream, an optimization absent from this generic benchmark.

Encoding and bounded decoding are independently checked on the host and
both emulated 68000 CPUs. No production format is frozen.

## Algorithms actually measured

`Codec.c` has a byte-sink interface. A count sink and a writing sink use exactly
the same encoder. Each block is at most 32 KiB, allowing absolute 16-bit match
positions without wrapping or a separate history buffer. Larger files would
use independent blocks, not larger dictionaries or file-sized workspace.

| Prototype | Main workspace | Match history / representation |
| --- | --- | --- |
| Raw | Scalar state | Copy bytes. |
| RLE | Scalar state | Literal runs up to 128 bytes; repeated runs up to 130. |
| LZSS 1K | 512 × 16-bit hash positions | 1 KiB history; matches 3–66 bytes. |
| LZSS 2K | 1,024 × 16-bit hash positions | 2 KiB history; matches 3–34 bytes. |
| LZSS 4K | 2,048 × 16-bit hash positions | 4 KiB history; matches 3–18 bytes. |
| Huffman | Frequencies, tree parents, codes and lengths | Per-block canonical codes, maximum 15 bits; 256-byte code-length header. |
| LZ4 2K | 1,024 × 16-bit hash positions | 4 KiB search history; variable literal/match lengths; standard LZ4 block format. |

LZSS uses a flag byte for eight tokens and two-byte matches. A shift/add/XOR
three-byte hash finds **one candidate**, with no exhaustive search or unbounded
chains. Every skipped source position is indexed. This is a deliberately simple
baseline: bounded two/four-candidate searches may improve ratios within similar
workspace budgets, but have not been qualified here.

LZ4 similarly uses one hash candidate, bounded to a 4 KiB history even though the
format permits larger distances. It follows the final-literals and last-match
constraints in the [official block specification](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md).
Its output is decoded by the independently installed host `lz4.block` library.
The library's standard compressor is not used for native timing or encoded sizes.

The Huffman builder uses bounded linear searches to construct a tree. On an
excessive code depth it falls back to an eight-bit code for every byte. Its
256-byte length table is intentionally simple; packing lengths or using a
predefined tree could reduce overhead. This prototype does not combine Huffman
with LZ matching.

## Native measurements

Both AS3000 3.01 and Neo 3.15 execute the same freestanding `-m68000 -Os` code
in disposable MAME RAM. No NOR writes or ROM patches occur. Interrupts are
masked, scheduler time is captured at executed phase-marker writes, and the
68000 output is compared **byte-for-byte** with the host encoder's output.
The host then decodes using independently implemented readers (and the standard
LZ4 library). Private firmware images are hash-checked by the reused fixture.

Inputs are repository prose, C source and synthetic data, not representative
personal AlphaWord/BetaWriter documents. Corpus paths are in the runner.
Timing is the sum of a count-only pass and a second pass writing into RAM.
It excludes physical flash programming, CRC generation, journal publication,
normal OS interrupts and editor normalization. These are prototype C timings,
not optimized assembly limits or physical-device measurements. Per-byte sink
calls add overhead; a production buffered/bulk sink could reduce it.

| Codec | Prose bytes (11,326 input) | AS3000 two passes | Neo two passes |
| --- | ---: | ---: | ---: |
| Raw | 11,326 | 0.329 s | 0.159 s |
| RLE | 11,381 | 0.512 s | 0.247 s |
| LZSS 1K | 9,068 | 1.44 s | 0.70 s |
| LZSS 2K | 8,365 | 1.37 s | 0.66 s |
| LZSS 4K | 7,741 | 1.30 s | 0.63 s |
| Huffman | 7,186 | 1.52 s | 0.73 s |
| LZ4 2K | 9,051 | 1.15 s | 0.56 s |

The precise native phase times are printed by the runner; rounded figures above
summarize the final combined build, whose compiler inlining differs from the
earlier six-codec build. Codec ratios are independent of those timing differences.

| Codec | C source (10,327 bytes) | Zeros (32,768 bytes) | Random (32,768 bytes) |
| --- | ---: | ---: | ---: |
| RLE | 9,116 | 506 | 33,024 |
| LZSS 1K | 5,062 | 1,058 | 36,864 |
| LZSS 2K | 4,679 | 2,050 | 36,864 |
| LZSS 4K | 4,506 | 3,871 | 36,862 |
| Huffman | 6,389 | 4,352 | 33,024 |
| LZ4 2K | 5,294 | 139 | 32,898 |
| Host raw DEFLATE, ratio reference only | 2,993 | 46 | 32,778 |

Host raw DEFLATE produces 5,224 bytes for the prose sample. Its encoder was
**not ported or timed on the 68000**, and these ratios are not a claim that
stock zlib meets the stack budget.

The 2 KiB LZSS C-source case takes about 0.99 s on AS3000 and 0.48 s on Neo
for both passes. On random 32 KiB data, the same prototype spends about 5.33 s
and 2.57 s respectively before rejecting compression. This motivates an early
count-pass cutoff or an optional incompressibility heuristic; a heuristic must
only select raw storage, never compromise correctness.

RLE handles the zero input in roughly 0.29 s / 0.14 s across two passes. The
LZ4 prototype uses roughly 1.81 s / 0.87 s but produces only 139 bytes. Such
run-dominated data can be treated separately without imposing an entropy coder
on every normal file. Removing a known editor gap losslessly may be preferable
to encoding it at all, but remains an owner-specific transformation.

## Expanded prose and native decoder comparison

Five pinned Project Gutenberg editions add 32 KiB each: Alice, the Pride and
Prejudice edition (the selected excerpt includes its introductory prose),
Frankenstein, Sherlock Holmes and the Federalist essays. Sources and complete
input SHA256 values are in `corpus.json`. The runner normalizes CRLF to LF,
skips 4,096 bytes after the START-marker line and takes the next 32,768 bytes.
The original technical prose, C source, zero and random samples remain too.
These are multiple prose styles, not native AlphaWord/BetaWriter documents.

`Decode.c` adds bounded RAM-destination decoders. LZSS needs no index while
decoding: already produced destination bytes supply its history. Huffman uses
an eight-bit prefix lookup table for short codes, with a bitwise fallback for
longer codes. This is faster than a purely bit-at-a-time tree walk; the measured
slowdown below is not based on deliberately choosing that naive decoder.

| 32 KiB prose excerpt | LZSS 2K bytes | Huffman bytes | AS3000 LZSS decode | AS3000 Huffman decode |
| --- | ---: | ---: | ---: | ---: |
| Alice | 22,932 | 19,265 | 0.306 s | 0.655 s |
| Pride edition | 20,804 | 18,087 | 0.280 s | 0.690 s |
| Frankenstein | 24,447 | 18,427 | 0.320 s | 0.634 s |
| Sherlock | 23,782 | 19,282 | 0.312 s | 0.657 s |
| Federalist | 23,013 | 18,597 | 0.307 s | 0.670 s |
| **Total / mean decode** | **114,978** | **93,658** | **0.305 s** | **0.661 s** |

Huffman occupies about 57.2% of the 160 KiB combined input, versus 70.2% for
the current one-candidate LZSS 2K matcher: 18.5% smaller than the LZSS output.
It wins in size on every added excerpt. Mean AS3000 writing-pass encode times
are 1.807 s for Huffman and 1.936 s for LZSS 2K, excluding the count pass.
Mean Neo decoder times are approximately 0.319 s and 0.147 s respectively.
The native timings cover RAM input/output and code, not physical flash wait
states, reading CRCs, display updates or programming/erase latency.

The Huffman decoder frame is 940 bytes plus the 52-byte common dispatcher;
the LZSS decoder uses the 52-byte dispatcher frame without a history/index
allocation. Helpers/caller frames still add to peak usage. All seven encoders,
decoders and the target harness together occupy 3,676 bytes of m68k code in
this build, with no writable static workspace or allocator dependency.

The index size is **not an exhaustive-window search**. LZSS 2K stores one
16-bit source position in each of 1,024 hash buckets and checks that one
candidate, at most 2 KiB behind the current source position. It can miss good
matches. Its history limit and index allocation happen both to be 2 KiB but
are distinct concepts; the source is already in RAM. Larger/bounded candidate
sets could improve ratio, so these results compare concrete small encoders,
not the best theoretically achievable LZSS parsing against Huffman.

### Reservoir optimization and code size

The first eight-bit-table Huffman decoder rebuilt an overlapping input word
and a global bit offset on every symbol. Keeping a 16-bit reservoir instead
refills once per consumed input byte, with the same canonical tables and bounds
checks. Mean AS3000 decode time on the five excerpts falls from 0.856728 s to
0.661133 s (22.8% less time), and Neo from 0.413 s to 0.319 s. The table above
now reports that optimized decoder. The frame grows by eight bytes and code
shrinks by twelve. This does not change the compressed format or encoded sizes.

GNU m68k `nm -S` reports 636 bytes for the Huffman encoder body and 590 for the
optimized decoder body: 1,226 bytes combined, excluding shared public dispatch,
sink interfaces and archive framing. The entire seven-codec target with its
test harness is only 3,676 bytes. Codec code is paid once in FileManager, not
once per archived record. The initial 256-byte codebook cost is already in the
reported encoded sizes; packing two 0–15 code lengths per byte could halve
that cost in a future format. One moderately sized text file can offset the
code-size cost; tiny files need raw fallback or enough aggregate savings.

The optimized decoder passes 175 host round trips including truncation/mutation
guards and 18 targeted native Huffman cases (nine inputs on two models), each
with count/write/decode validation. Other codecs' native results are unchanged.
`--codec huffman --mame` selects that timing subset while retaining all host
codec checks. More aggressive lookup widths, a hand-tuned m68k loop or two-symbol
tables may help further, but larger tables trade transient stack space and
build time for throughput and have not been measured here.

### Context model estimate

`context-estimate.py CORPUS_DIR` estimates independent optimal Huffman bit counts
for each preceding-byte context, and for four fixed preceding-character classes
(whitespace, letters, digits, other). These are **host sizing models**, not
implemented codecs, bounded 68000 workspaces or timing results. Single-symbol
contexts use one bit per symbol; side-table costs use the explicit assumptions
printed by the script.

| Five 32 KiB excerpts combined | Estimated stored bytes |
| --- | ---: |
| Order-0 with packed 128-byte codebooks | 93,018 |
| Full previous-byte model, sparse codebooks | 79,657 |
| Four classes, packed codebooks | 88,767 |

The modeled full order-1 improvement is about 14.4% beyond packed order-0;
four classes give about 4.6%. This is a real potential gain, not a guarantee
that an embedded representation achieves these totals. Dense 256×256 16-bit
frequency counters alone take 128 KiB; 256 independent 256-entry 16-bit fast
decode tables take another 128 KiB. Sparse tables, flash-resident models or
repeated input scans can reduce RAM, with added lookup/CPU/format complexity.
The measurements support optimizing order-0 before adopting full byte contexts.

## Stack and lifetime

GCC's final m68k stack reports show these individual frames:

| Frame | Bytes |
| --- | ---: |
| LZSS 1K index wrapper | 1,052 |
| LZSS 2K index wrapper | 2,076 |
| LZSS 4K index wrapper | 4,124 |
| Shared LZSS engine | 96 |
| LZ4 block encoder | 2,132 |
| Huffman encoder | 2,936 |
| Dispatch | 64 |

These are **frames, not whole-call-chain high-water marks**. Helpers, sinks,
caller frames, interrupt allowance, a flash buffer and copied RAM worker add
to the peak. Production must check the real available hardware-stack margin;
passing the disposable fixture does not prove every applet call context safe.
Selecting the 1 KiB mode does not reserve the 4 KiB index: separate noinline
wrappers have separate automatic frames. None of these arrays contributes to
the applet's permanent A5/RAM reservation. The earlier encoder-only target plus
timing sink was 2,284 bytes; the expanded encoder/decoder target is 3,676 bytes.

The host harness allocates source/output buffers for testing; those allocations
are **not** part of the embedded codec. The target encoder uses no allocator,
has no unresolved library helpers and retains no writable global state.

## Why not simply LZ78/LZW, heatshrink or DEFLATE?

LZSS and LZ4 are members of the LZ77 family. The important choices here are the
match finder, its workspace and the token framing, rather than treating LZ77
and LZSS as entirely unrelated algorithms.

LZ78/LZW are possible, but their explicit growing dictionary also affects the
decoder. A straightforward 4,096-entry LZW prefix/suffix table uses about
12 KiB before reconstruction scratch and encoder indexing. Much smaller reset
dictionaries could be tried; neither their ratio nor 68000 cost is measured
here. They are less attractive as the first tiny-stack implementation.

[Heatshrink's fixed-size state types](https://github.com/atomicobject/heatshrink/blob/master/heatshrink_encoder.h)
can be automatic objects: fixed-size allocation does not require C `static`
storage duration. That remains a reusable LZSS implementation to compare,
provided its configured window/input/index buffers fit the transient stack.
It has not been incorporated into these measurements.

[zlib's documented encoder memory formula](https://zlib.net/zlib_tech.html)
gives roughly 268 KiB at default settings and around 9 KiB at windowBits=9,
memLevel=1, with platform/build variation. Even the small configuration is
uncomfortable as a nested stack arena alongside firmware, sink and worker.
That is an implementation tradeoff, not a requirement of the DEFLATE format:
a custom source-in-RAM encoder and destination-backed decoder could avoid
duplicating history, at the cost of more format/code complexity. The measured
Huffman/LZSS experiments do not establish its eventual stack requirement.

## Direct-to-flash plan

**Yes: size before writing.** There is no need to buffer the whole result or
write an expanded compressed version and erase it afterward.

1. Quiesce the owning editor and prevent source changes, deletion or allocator
   relocation for the operation. Stack-only state avoids moving the source via
   an extra heap allocation, but is not a substitute for this lifetime rule.
2. Run the selected deterministic encoder with a count sink. Include its codec
   tables, block headers, envelope overhead and alignment when comparing with
   raw storage. Collect the source/metadata checksum and exact final extent.
3. Select compressed only when the **complete stored representation** is
   smaller. A count pass may safely stop once its monotonically increasing
   output count already exceeds the entire raw representation's budget; the
   current prototype does not yet implement that early exit.
4. Check space and required scratch/recovery reservations before any writes.
   Establish the existing journal/scanner-gate transaction where required.
5. Reset the same stack workspace and repeat the encoder into a small stack
   output buffer, e.g. 128–256 bytes. Program each filled buffer with the RAM
   flash worker. If raw won, copy through the same buffered sink.
6. Bound the second pass to the measured extent and verify count, checksum and
   programmed readback before publishing the footer/commit. A changed source
   must fail closed rather than overwrite the following image. Compression is
   not an interruption-recovery or commit protocol.

Independent blocks allow different raw/compressed choices without long-lived
dictionaries. A small bounded array of per-block lengths/codecs can live in
the outer stack frame during both passes; otherwise re-counting each block
during the write phase trades more CPU for less plan storage. The current
fixture measures one block, not a complete multi-block archive writer.

For Huffman, retaining its derived codes in the outer transient workspace can
avoid rebuilding the tree in the second pass, and an exact bit count can be
computed from symbol frequencies without emitting all bits into a count sink.
Those optimizations are not included in the simple identical-pass benchmark.

## Which code actually must be in RAM?

The compressor need **not** all execute from RAM. It can run from ordinary
applet ROM while the flash is in read-array mode:

```text
ROM compressor -> fill stack buffer
              -> call RAM worker: mask IRQs, program, poll, restore array mode
              <- worker returns only when ROM fetches are safe again
ROM compressor -> continue
```

While a chip is busy or in command/status mode, all executed code, constants,
source bytes and relevant stack state must be in RAM. A RAM worker cannot
call a ROM sink/helper or return early on timeout while the chip is still busy.
An unresolved busy/error path must stay in RAM or establish a proven safe chip
state before returning. Conservative whole-chip treatment avoids depending on
unqualified simultaneous read/write or suspend behavior.

The copied worker itself can also be stack-local for the operation. This adds
no permanent SDK/app RAM cost. The alternative is a combined compressor/writer
RAM capsule, but these experiments show no need to choose that larger design
just to stream bytes. The count pass performs no flash writes and needs no RAM
code relocation. Real flash programming/recovery is **not exercised** by this
codec benchmark; existing private worker research supplies that separate layer.

## Reproduction and validation

From `betawise/`:

```sh
python3 research/flash-b3/compression/evaluate-codecs.py
python3 research/flash-b3/compression/evaluate-codecs.py --mame
```

For the expanded corpus, download the five `corpus.json` URLs to an external
directory as `alice.txt`, `pride.txt`, `frankenstein.txt`, `sherlock.txt` and
`federalist.txt`. Pass `--corpus-dir /path/to/corpus` to either command. Downloads
are explicit setup; tests perform no network access and reject changed hashes.
The downloaded books are not checked into this repository.

Requires host C99/Python, the existing Python `lz4` package, GNU m68k tools,
and for native timing the existing private ROM inputs and local MAME build.
`--model as3000` or `--model neo` selects one platform. Models run with
disposable firmware/RAM, a private working directory and `-noreadconfig`.
No saved user session is opened. The injected target deliberately overwrites
the disposable fixture's RAM arena and never returns to the OS afterward.

Expanded results (2026-12-14): **175 host round trips passed** across seven
codecs, nine samples and short/structural boundary cases. Host checks also
reject 32 truncated prefixes per nonempty test, and check output guards after
32 deterministic byte mutations. **126 native MAME cases passed**, each
performing count, RAM-write and decode passes, checking encoded and decoded
bytes and unchanged NOR. The default four-sample subset remains available.
Python compilation and `git diff --check` passed.
Raw results and temporary firmware/captures are disposable; this summary is
retained. No exhaustive fuzz/production decoder qualification, real flash sink,
physical hardware timing or production codec selection is claimed.
The required full precommit sequence was not run because this changes isolated
research only and makes no commit.

## File Manager codec selection

The native encoder uses a 1 KiB LZ77 history and dynamic Huffman codes.
It falls back to raw data when compression does not reduce record size.
Five 32 KiB prose samples occupied 93,512 bytes with the original packed
Huffman format, 93,612 with contiguous Huffman, 93,508 with literal-only
DEFLATE and 87,486 with LZ77. These historical totals include envelopes,
alignment and footers. Saving 20 bytes per record did not justify splitting
the payload across the header and body.

One decoder handles native DEFLATE and desktop gzip. Native verification
can use a 1 KiB history ring without allocating the expanded file. Gzip
imports may need the full 32 KiB window. Restore reads history from the
destination file. Stored-byte CRC verification is possible before restore,
while decoded gzip CRC and length checks require expansion.

The prototype with separate native and gzip readers occupied 77,560 bytes
on AS3000 and 79,662 on Neo. Sharing the reader reduced those figures to
75,432 and 77,562. These pre-USB builds measured the codec decision only.
See the [current image and stack audit](../archive-record-v0.md) for whole
applet measurements.

### Prefix table tradeoff

Mean MAME seconds to decode five 32 KiB desktop gzip level 6 excerpts,
including CRC and length checks. Peak stack is for the isolated decoder
probe. The 6+6 tables fit in the existing scratch union. Increasing both
tables from 64 to 256 entries saved about 1.6% and cost 708 bytes
of additional stack.

| Literal and distance bits | Table bytes | AS3000 s | Neo s | Peak stack B |
| --- | ---: | ---: | ---: | ---: |
| No table | 0 | 2.016 | 0.973 | 1,304 |
| 5+5 | 128 | 1.736 | 0.838 | 1,300 |
| 6+6 | 256 | 1.612 | 0.778 | 1,300 |
| 7+7 | 512 | 1.607 | 0.775 | 1,496 |
| 8+8 | 1,024 | 1.586 | 0.765 | 2,008 |

The historical source-rewriting probes targeted the retired packed format.
Run the [archive tests](../../../applets/FileManager/tests/archive/check.py)
against current sources. For independent host experiments in this directory,
run `python3 ZipProbe.py` to verify ZIP reuse of raw and DEFLATE payloads
and `python3 compare-members.py CORPUS_DIR` with the five pinned books to
verify concatenated and individually indexed gzip members. At 32 KiB per
member the separate offset index and members cost 11.28% over whole books.
Neither experiment changes the USB format.
