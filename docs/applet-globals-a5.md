# Applet globals with the stock toolchain: A5 data access

Status: **FIXED in the library (OS3K_GLOBAL)**; general compiler support still open.

## Problem

`os3k.lds` links `.text` and `.bss` both at address 0. The header's `ramUsage`
is `__os3k_bss_size`, and System 3 allocates that many bytes of RAM for the
applet and installs the block's base in A5 before every message (see
[AppletSendMessage](appletsendmessage-closure.md)). The `.bss` offsets are
therefore A5 offsets.

With the stock GCC (`-mpcrel`, since the toolchain patches were reverted),
references to `.bss` symbols are emitted PC-relative, so they resolve to the
same offsets **inside the applet image**. The library's `BwProcessMessage`
stored `g_pCurFont`/`g_LcdWidth`/`g_LcdHeight` on `MSG_INIT` at image offsets
0x06..0x0C, i.e. over the applet's own header (`romUsage`, `ramUsage`,
`settingsOffset`).

Observed (DANA-emu, System 3.15 NEO image in RAM, 2026-12-14): after
`MSG_INIT`, System reads the corrupted `settingsOffset` (header +0x0C,
0xAF8E0000), walks it as the applet's settings record table (callers
0x00417664 -> 0x00427B08) and faults. Every applet built with the library is
affected (HelloWorld, DanaSdProbe). On a device that executes applets from
flash, the same stores are stray writes to the flash chip.

## Library fix

`os3k.h` adds:

* `OS3K_A5_DATA(ptr)`: converts the PC-relative address of a `.bss` object into
  its runtime address `A5 + (ptr - __os3k_image_base)`.
* `OS3K_GLOBAL(var)`: the lvalue of `var` in the A5 block.

`os3k.lds` defines `__os3k_image_base` (link address 0). `os3k.c` keeps its
state in one `struct BwRuntime_t` accessed through `OS3K_GLOBAL`. The applet
ABI (header layout, A5 ownership, message dispatch) is unchanged.

## Rule for applet code

Every global or `static` variable with storage in `.bss` must be accessed as
`OS3K_GLOBAL(var)`. Initialized data is not available (`.data` is discarded).
Constant tables in `.rodata` are read normally.

## Validation

| Case | Result |
| --- | --- |
| DanaSdProbe + SD Manager + Restore Palm with the fixed library, DANA-emu | PASS: all applets initialize, System reaches AlphaWord |
| Same applets with the previous library | FAIL: fault at 0x00427B16 during "Initializing Applet" |

Open: compiler-level support for plain globals (upstream `-msep-data` / GOT
loader plan, commit 27f0ef9).
