# Native file tables and moves

## Storage model and evidence

Folders are applet-owned file tables selected with `FileSetFolder`, not nested
directories. Folder selection is independent of applet identity and execution.
The manager restores the previous file folder after each event. System context
zero and the global clipboard are deliberately excluded from the browser.

The tag is **16 bits**, stored at offset `0x46` of the `0x48`-byte file entry.
It is distinct from the 16-bit file ID at `0x44` and from the byte-sized group
argument of `FileCreate`. `FileAccessTag` reads/writes a word, and
`FileFindByTag` compares that word within the selected applet table, with an
active-user filter. No universal extension/type registry has been established.

Stock firmware uses tags as stable record/shortcut identifiers. In the local
AS3000 ROM disassembly, `0x4C235A` stores a zero-extended byte from the shortcut
mapping table as a tag; `0x4C1D3A` and `0x4C2260` look up that mapping through
`FileFindByTag`. The native password dialog reads the current file tag at
`0x4C8D64` and compares it with File-key codes immediately afterward (for
example `0x2D`, File 1). The tag services themselves are at `0x4E28BE` and
`0x4E2902`. These observations establish a shortcut role for these callers,
not a contract for every proprietary applet. Do not reinterpret or rewrite tags
as file extensions.

There is no public enumeration call. The prototype probes exact nonzero IDs
through `FileResolveId`, 128 per idle event, skipping clipboard and size-query
selectors. A flag-only timer wakes the foreground for successive slices;
scanning is paused during USB and modal operations and cancelled on focus
loss. It keeps up to 255 IDs (the inspected folder count is byte-sized).
It does not assume a particular high/low byte partition or read ROM-specific
RAM table addresses. Full enumeration costs up to 65,535 probes per refresh;
latency on physical hardware remains to be measured. Entries appear as found.

## Move contract

Moves currently support ordinary, unflagged files. They preserve logical bytes,
name, tag, password, and sequential position, and assign a new destination ID.
They reject any file testing positive for flags `0x01`, `0x04`, or `0x08`, whose
broader semantics remain unresolved; an API error also rejects the move.
They reject a destination tag collision rather than overwrite an existing file.

The destination is allocated first. Each 128-byte chunk is copied and read back
for comparison, then the destination length is checked. Only afterward is the
source deleted. Copy/verification failure deletes the partial destination and
retains the source, restoring its position. Cleanup failure is reported; source
delete failure leaves both copies and reports that outcome. Empty files use
the same path. This is not an atomic or power-loss-journaled transaction.

Saved/undo length, retained bytes past EOF, allocator reservations, opaque flags,
and live mirror bindings are not transplanted. Copying into another applet does
not convert its data format or ensure that the receiving applet understands it.
Special editor/linked files need an applet-specific move contract before support
can be enabled. Rename and delete remain native file API operations; deleting a
stock applet's expected record may change that applet's behavior.

## AlphaWord as a source editor

For writing Python in AlphaWord, prefer an explicit **Run from AlphaWord** or
**Import from AlphaWord** operation in MicroPython over moving the native record.
Running reads a snapshot while leaving the original editable in AlphaWord;
importing creates a Python-owned source copy with a destination-specific tag.
Neither operation should carry AlphaWord's shortcut tag into the Python folder.

The import path needs a bounded native-to-plain-text conversion that preserves
indentation, normalizes line endings, and handles native character encoding and
formatting tokens explicitly. It must not silently change code characters or
strip significant whitespace. The existing clipboard plain-text conversion is
evidence for conversion behavior, but its documented output-limit concern means
it is not yet a suitable general import implementation.

MicroPython currently executes a 511-character REPL input buffer using
`MP_PARSE_SINGLE_INPUT`; it does not load stored script files. Supporting this
workflow requires a script loader and `MP_PARSE_FILE_INPUT` execution, with
source naming for tracebacks and explicit memory limits. This is proposed work,
not functionality provided by the manager's raw move operation.
