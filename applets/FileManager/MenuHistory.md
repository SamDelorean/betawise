# Shared menu rendering and navigation

The Neo applet, file and move-destination lists and USB status screen use
[`SmallList`](../../os3k/os3k_small_list.h) from the common SDK static library.
It is linked only by consumers. FileManager owns separate `SmallListState`
instances for the applet browser, file browser and temporary move picker. The
common controller handles unmodified Up/Down/Home/End keys and keeps the
selection visible without moving the viewport until it reaches an edge.
Empty folders have no selection; the first discovered file initializes it.

Each draw requests visible rows through callbacks. File labels use a temporary
64-byte buffer; no labels, callbacks or contexts are retained by the menu core.
The common canvas draws clipped text, headers, footers and inverted selection
rows. The font picker uses the same canvas and navigation with a lazy family
neighbor model, keeping family grouping and size preference outside the core.

The renderer queries the built-in font on each draw. It neither allocates ROM
dialog objects nor pumps keyboard/system events. FileManager owns scanning,
folder changes, accept/cancel actions, file mutations and USB lifetime. AS3000
keeps its native character display and legacy destination chooser.

Validation: from the repository root, `python3 tests/ui/check-small-list.py`
checks indexed/lazy navigation, empty/singleton lists, key filtering, callbacks,
partial redraws, clipping and unsupported-display contracts.

The Neo ISP1763 USB backend and installed-app test runner are included here.
USB qualification is restricted to the reviewed firmware/controller profiles
documented in [USB operation and tests](USB.md).

The Neo USB runner
(`python3 applets/FileManager/tests/check-usb-neo.py`) also
checks complete native-font bitmaps against independently authored references
from the pinned ROM font: USB modes, populated/empty folders, metadata,
selection, Home/End scrolling and Up after scrolling beyond the viewport.

Shared-menu acceptance (2026-12-06): all three Neo USB cases passed, as did
BibleWise's 26-checkpoint family picker and BetaWriter's 65-checkpoint font
suite. The BibleWise cursor assertion now expects the native grid's 12-pixel
left origin; an isolated original-picker build reproduced that coordinate.
Screens use exact local ROM-font bitmaps, independent cursor assertions and
three identical controller RAM samples on disposable sessions.

The canonical `python3 tests/mame/asneo/check.py` passed all ten default extra
groups (105 assertions), including Logo text and graphics. Writer also passed
five no-provider checkpoints and nine retained-session font checkpoints. The
resume runner waits for the retained font's expected height rather than the
fresh-session setup font.

Reproduce picker acceptance with the pinned Neo 3.15 ROMs, KJV data, generated
font packages and local MAME build used by the existing runners. Output paths
must be unused disposable directories:

```sh
make -C os3k -j2
python3 tests/ui/check-small-list.py
python3 tests/mame/asneo/check-biblewise.py --case family-picker --output /tmp/menu-bible
python3 tests/mame/asneo/check-writer.py --case fonts --output /tmp/menu-writer
python3 tests/mame/asneo/check-writer.py --case fonts-no-providers --output /tmp/menu-empty
python3 applets/FileManager/tests/check-usb-neo.py
python3 tests/mame/asneo/check.py
```

For retained-session acceptance, use `check-writer.py --case fonts-resume`
with `--session /tmp/menu-writer --no-build`, using the same immutable writer
image as the initial font suite (`--image-dir` can pin its ELF/image pair).
The USB runner needs its local emulator socket; none of these procedures use
a physical device or user session. Raw captures and logs are disposable.

The initial consolidation increased production ELF text plus initialized data
by 1,080 bytes in BibleWise, 914 in BetaWriter and 952 in FileManager; total
declared RAM grew by 16, 16 and 8 bytes respectively (including initialized data).
This unifies maintenance and behavior; it does not yet reduce installed flash
use through dynamic sharing.

### Implementation simplification, 2026-12-06

The follow-up removes the navigation model descriptors and canvas wrapper.
Indexed navigation uses direct arithmetic; the font picker supplies only its
family-neighbor function. Font-size changes normalize the top family once,
instead of repeating that search during every draw. Arrow availability reuses
the parsed face, and the mutable stack label replaces a second family buffer.
The picker exposes decoded navigation rather than redundant Move/Edge helpers.

Menu identities now use bytes, with 255 reserved for no selection. Each state
is four bytes including word-alignment padding: a three-byte aggregate exposed
a real odd-address word-copy fault in Neo acceptance. The state type explicitly
requires two-byte alignment for embedded members and snapshots. The contract
test covers the highest valid index (254), empty/singleton lists and nested
pickers. The small-font and unsupported-display guards remain in place; drawing
callbacks use the core's row geometry and documented horizontal bounds.

Fresh production rebuilds with the local OS3K GCC 12.2.0 toolchain measured
the integration working tree, including the pending Neo USB backend for
FileManager. These are before/after simplification measurements, rather than
sizes of a standalone menu-only checkout:

| Applet | Image before | Image after | Flash saved | RAM before | RAM after |
| --- | ---: | ---: | ---: | ---: | ---: |
| BibleWise KJV | 1,306,582 | 1,306,200 | 382 | 304 | 284 |
| BetaWriter A000 | 65,528 | 65,170 | 358 | 3,172 | 3,152 |
| FileManager | 25,646 | 25,296 | 350 | 4,616 | 4,612 |

All values are bytes: image sizes are actual `.OS3KApp` lengths, and RAM is
the ELF's `__os3k_ram_size` reservation. This saves 1,090 flash bytes and 44 RAM
bytes relative to the first shared implementation, preserving the shared
architecture. It recovers part of that refactor's flash overhead rather than
making a claim of net savings against the original specialized menus.

The same deterministic procedures above passed after simplification: BibleWise
26 checkpoints; Writer 65 font, five no-provider and nine retained-session
checkpoints; all three Neo FileManager USB cases; and the canonical default suite's
ten groups/105 assertions. The slowest of 21 measured picker inputs was 270.88 ms
(300 ms ceiling). Original bitmap references were reused. The core-profile
MicroPython and Logo images were verified byte-identical after the final
alignment correction. Raw sessions, captures and build logs are disposable.
