# Applet RAM model with the stock toolchain (-msep-data)

Status: **IMPLEMENTED** (follows Kirk Meyer's plan, commit 27f0ef9,
`m68k-elf/tests/{crt0.S,test.lds,build.sh}`), completed with the loader steps
that commit lists as missing.

## Problem it solves

With `-mpcrel` and `.bss` linked at 0, the stock GCC addresses globals
PC-relative, so they land inside the applet image. The library's
`BwProcessMessage` stored `g_pCurFont`/`g_LcdWidth` at image offsets
0x06..0x0C, over the applet header (`romUsage`, `ramUsage`,
`settingsOffset`). System 3 then walked the bogus `settingsOffset` as the
applet's settings record table and faulted (callers 0x00417664 -> 0x00427B08,
fault at 0x00427B16; observed in DANA-emu with the NEO System 3.15 image in
RAM). Every applet built with the library was affected; on a device running
applets from flash the stores are stray writes to the flash chip.

## Model

* Code and constants: ROM (the applet image), linked at 0.
* GOT, relocation list, `.data`, `.bss`: the RAM block that System 3 allocates
  from the header's `ramUsage` and installs in A5 before each message, linked
  at 0x80000000. Compiled with `-msep-data`, A5 is the GOT base.
* The initial image of GOT + relocation list + `.data` is stored in ROM after
  the code; the footer follows it.
* An 8-byte control block ('BWRT', A5) closes the RAM block.

## Loader (os3k/crt0.S, header entry point `__os3k_entry`)

On `MSG_INIT`, or on any message when the control block does not match the
current A5:

1. copy the RAM image from ROM to A5 and clear `.bss`;
2. Kirk's fixups: every GOT word, then every word named by the relocation list,
   gets the ROM base (value < 0x80000000) or A5 (value >= 0x80000000, bit 31
   cleared) added;
3. write the control block.

Then the message goes to `BwProcessMessage`.

## Build (Makefile.common)

Two links, as in `build.sh`: the first sizes the relocation list (R_68K_32
fields at link addresses >= 0x80000000; ROM fields such as the header are not
listed), the second places it; `objcopy --update-section .data.reloc` fills it.

## Notes

* A GOT entry whose value is 0 ends Kirk's GOT loop. The only symbol at 0 is
  the applet header; do not take its address through the GOT (the library
  does not).
* Hand-written assembly that addresses `.bss` as `label.w(%a5)` must subtract
  the RAM link address (0x80000000). `applets/EhBASIC` still uses the old form
  and does not link yet.
* OS3K Dana: the library's extended-font terminal drives the NEO LCD controller
  directly (`LCD_CMD_REG_LEFT/RIGHT`, 0x01000000/0x01008000), which the Dana
  does not have; there it uses the display services instead (see
  `docs/dana-sd-services.md`, "Display (v3)").

## Validation

| Case | Result |
| --- | --- |
| DanaSdProbe, HelloWorld, SD Manager, Restore Palm build | PASS |
| SD Manager in DANA-emu (OS3K Dana in RAM): init, menus, AlphaWord file list, copy to SD | PASS |
| DanaTerminalProbe in DANA-emu: 10 rows of 16 px, scrolls to `Line 6`..`END`, no NEO LCD writes | PASS |
| Same applets with the old -mpcrel model | FAIL: fault at 0x00427B16 during "Initializing Applet" |
