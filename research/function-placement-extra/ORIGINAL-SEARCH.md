# Original full placement search — 2026-11-30

`make OS3K_OPTIMIZE=full` now uses the original three-restart search, without
NumPy or saved layout inputs. Full search is the default;
`OS3K_OPTIMIZE=objects` selects faster ordinary object placement. This is the
original heuristic's complete 66,000 proposals, not an exhaustive permutation
search. No adaptive stopping, different objective, RAM section reordering, or
saved-layout mechanism was added.

## Measured Extra result

Cold optimizer/package invocations, using identical frozen compiler objects,
archives, SDK and tool snapshots, with no persistent assembly cache:

| Mode | ROM bytes | RAM bytes | GOT bytes | Wall time |
| --- | ---: | ---: | ---: | ---: |
| Ordinary object placement | 214,056 | 80,404 | 760 | 12.227 s |
| Original full search | 213,828 | 80,360 | 716 | 27.361 s |
| Full, independent repeat | 213,828 | 80,360 | 716 | 28.113 s |

Full saves **228 ROM bytes and 44 RAM bytes**. Its wall time includes generating
its own checked baseline (12.984 / 12.933 s), searching (3.766 / 3.909 s), and
relinking/packaging the selected order (9.963 / 10.665 s). Model extraction and
other orchestration account for the remainder. Host scorer compilation takes
0.059 / 0.053 s. These are cold link/optimizer timings from existing compiler
objects, not a clean compilation of all MicroPython sources.

Both full runs produce the same flat image SHA-256:
`d907ce25d701270ff4e10ac59def357d019fee54479f1acba5d205915fd40b38`.
The ordinary image is byte-identical to the retained original baseline:
`ccae14a03954afc92e5b9027dbb2ba3c3b348261f2bf66f90f86bcab339cf6c7`.
The chosen section order matches the historical original search. The new full
image is not claimed to be byte-identical to the old experimental rebuild.

## Algorithm fidelity

The original search starts from input, graph, then input order, with 22,000
proposals per restart. It pins the entry section; preserves graph-neighbor
insertion order; uses the original insert/reverse proposals, cooling schedule,
PCG64 stream, and acceptance rules; and retains the original island insertion
boundary policy when rebuilding the selected order. The model comes from the
freshly checked ordinary baseline, including its existing instruction sizes and
islands. No external order file is consumed.

The retained experiment source was corrected after the original search: the
original ranking credited four extra ROM bytes per eliminated GOT slot. The
port preserves that historical ranking (24 weighted bytes per retained slot)
to reproduce the original algorithm and winner. This credit is only a ranking
weight: all reported savings above are actual linked ROM/RAM sizes. Changing
that coefficient to the corrected model changes the search trajectory.

`validate_original_port.py` independently runs the original NumPy reference
with the historical ranking restored, and compares the port. It verified:

- Identical 1,418 sections, 3,133 calls, hard references and protected slots.
- 20,000 mixed scalar/vector RNG operations match NumPy's original stream.
- All 66,000 proposal orders, scores and accept/reject decisions match.
- The winning order equals the retained historical winner.

The complete trace hash is
`f5c81fb36be1e2ea2672a52d0662d3b76e9e64c7877fd1957060cff42d07df0e`.
Reference search took 57.236 s. The native port with the same expensive full-order
trace hashing took 6.060 s; production search without trace hashing took
3.766–3.909 s. NumPy is used only for this archived comparison, never for an
applet build. Final rebuilds forbid NumPy imports and set the external layout
hint environment variable to a nonexistent file to verify it is not read.

## Equivalent speedups

A tiny C99 host scorer replaces per-proposal NumPy allocations. The Python
policy and fixed PRNG retain the original decisions. Model arrays, strides,
target slots, graph degrees and scoring scratch space are precomputed and
reused in RAM. `HOSTCC` defaults to `cc`; full mode compiles the scorer into a
temporary directory. No Python package is added. Existing layout-result reuse,
assembly rendering caches and equivalent bitset island planning remain enabled.
GNU ld and normal relocation, range, alignment and provider checks remain the
final authority. Unsupported bulk/pre-entry layouts retain their checked
ordinary baseline.

## Reproduction and ABI isolation

`compare_original.py` freezes inputs/tools, rebuilds ordinary/full/full, verifies
sizes and repeat identity, and records profiles in `original-port/final/`.
`bench_original.py` performs each invocation in a fresh process. The retained
Extra compiler archives use the historical zero-terminated startup/fixup ABI;
the replay therefore uses the matching frozen SDK and a bench-only legacy
packaging adapter. It does not roll back the independently updated bounded
fixup-table ABI in the working SDK. This isolates the placement comparison from
unrelated startup changes.

The committed compact result record is `original-port/build-summary.json`.
Full local artifacts: `original-port/final/results.json`; exact reference comparison:
`original-port/validation.json`. Native regression log:
`original-port-tests.log` (47 tests). Executed island regression log:
`original-port-islands.log` (352 m68000 states). Neo acceptance uses disposable
flash/RAM and the canonical deterministic LCD reader; its raw records, decoded
text and assertions are retained under `original-port/final/neo/`.

Final Neo acceptance passed all seven cases (57 offline assertions): backspace,
editing, terminal, history, completion, interrupts and modes. Raw evidence is
retained with the image manifest and LCD records under the path above.

The SDK snapshots, compiler archives, registry records and raw emulator captures
are retained local research artifacts, not commit contents. Replay scripts need
those inputs; the committed native tests run without them. The original replay
profiler is isolated in `profile_original.py` and has no saved-layout engine.
