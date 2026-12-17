# BetaWriter received-file preparation

Implementation and acceptance, 2026-12-12.

A file with flag `0x04` clear contains plain native text bytes, not trusted
editor records. Previously `DocumentsActivate` validated these bytes as tokens
and journal packets before calling the editable ROM initializer. Legitimate
accented characters in the token range could consequently be rejected.

`DocumentsValidate` now bounds the allocation/length first. For plain files it
checks text-byte validity (NUL, unsupported ASCII controls and DEL are rejected)
without interpreting token or history framing. Encoded files retain the existing
strict validation, including rejection of protected regions and foreign records.

Moving the check alone was insufficient. Native initialization can preserve
apparently valid framed controls in an unprepared file, consume gap/bookmark
bytes and translate certain other reserved bytes. BetaWriter therefore quotes
literal `8F`, `9D` and `A1..BF` bytes before initialization, using the supported
`B0 byte B0` representation. It reserves expansion space with bounded native
file writes before changing any source bytes, then expands backwards in place.
No allocation-spanning pointer, temporary file, clipboard scratch or new
permanent buffer is used. The automatic padding buffer occupies 64 bytes.

Only after the conversion completes does BetaWriter publish flag `0x04`; native
editor initialization then supplies the editable gap, caret and layout. Inputs
that need no quoting take the ordinary native preparation path. An allocation
rejection leaves the original plain bytes and clear flag available for retry.
A later editor/layout failure leaves a valid encoded file, so retry does not
quote it twice. This is not a power-loss transaction guarantee.

Fresh activation validates the prepared result before enabling the workspace,
then restyles the complete source on Neo. AS3000 retains literal Markdown text
and performs native editing/layout without font-style tokens. A clear flag also
forces reinitialization of a previously cached workspace. Reconciliation does
not inspect a plain received suffix as if it were an old undo journal.

## Reproduction

Initialize submodules and build the pinned toolchain separately with
`git submodule init` and `make toolchain` from `betawise/`. After final changes,
run `make clean`, `make all` and `make check-all`. Feature acceptance, from the
workspace root:

```sh
python3 betawise/tests/mame/asneo/check-writer.py --case received --font sans --no-build --host-timeout 1800 --output /tmp/writer-received-neo
python3 betawise/tests/mame/asneo/check-writer.py --case received --font sans --rom neo_3_01 --no-build --host-timeout 1800 --output /tmp/writer-received-old
make -C betawise/applets/BetaWriter AS3000=1
python3 betawise/tests/mame/asma3k/check-writer.py --case received --no-build --output /tmp/writer-received-as3000
```

The Neo image is shared between ROM versions. The old-ROM suite omits the
Neo-3.15-specific real System/Manager protocol fixture; its plain-file receipt
fixtures exercise the same public file calls and real File-key activation.

The tests publish exact bytes to inactive disposable files through public file
APIs, explicitly clear the flag, and verify the original bytes/flag before open.
They cover accents, all quoted reserved bytes, fake region/opaque framing,
reopening and receipt over a cached workspace. Neo additionally exercises real
NEO Manager reception into the active document, NUL and encoded-protection
rejection, and low-memory rejection/retry of the quoting step.

Neo acceptance compares the complete screen against independently generated,
verified font bitmaps and separately checks original source bytes, literal quote
records, style regions, editable gap, cursor and file flags. The full Sans profile
is required for this case: the generic terminal text reader intentionally does
not accept C1 bytes such as literal `8F`. Old Neo uses its independently extracted
ROM font. Cursor hiding and three identical controller-RAM samples retain the
normal firmware-call preservation protocol.

AS3000 checks exact native DDRAM with the hash-pinned ROM's character translation
table at `4EA62C` (the A004 producer at `4CD436` references it), plus independent
source, token framing, file-flag and editable-gap assertions. It explicitly
rejects unexpected Markdown style tokens. Both runners execute MAME inside their
disposable output directories with `-noreadconfig`; captures and logs are disposable.

## Acceptance results

Passed 89 received-file checkpoints: Neo 3.15 (33), Neo 3.01 (31), and AS3000
3.01 (25). Exact displays and independent source/flag/gap checks passed on all
three profiles. Neo 3.15 included the real native Manager receive path; both Neo
profiles passed the bounded low-memory rejection/retry case. AS3000's final
run also checked that no derived Markdown style flags appeared.

Supplementary regressions passed: Neo encoded protection (10), styled native
Manager transfers (9), and AS3000 foundation/edit/search/history (25). The lowest
observed reserved-stack margin in the received-file cases was 9,258 bytes on
Neo 3.15; Neo 3.01 and AS3000 each retained 9,494 bytes. Every 512-byte guard
remained intact. These are emulator observations of the exercised paths, not
physical-device or all-interrupt-path certification.

Required validation passed on 2026-12-12: submodule initialization, separate
`make toolchain`, then `make clean`, `make all` and `make check-all`, including
firmware-free CI and canonical Neo/AS3000 emulator suites. No required checks
were omitted. Generated evidence is disposable and is not archived.
