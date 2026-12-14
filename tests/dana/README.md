# OS3K Dana probes

Applets for OS3K Dana, System 3 adapted to the AlphaSmart Dana. They exercise
the Dana-only services of `os3k/os3k_dana.h` (`trap #8`). Build each one with
`make -C tests/dana/<Probe>` and install it with the Dana's applet tools.
They use private-use IDs (`applets/PRIVATE_IDS.md`).

## DanaSdProbe (`0xFF70`)

Press Ctrl+Cmd+D. On OS3K Dana: interface version, mount result, entry counts
for the card root and its `backup` folder, then the first root file with its
size and first bytes; the card is powered off again at the end. On AS3000,
Neo and Neo2 it shows "Not OS3K Dana", and `DanaSdMount()` returns -1 without
executing `trap #8`.

## DanaTerminalProbe (`0xFF71`)

Runs on focus. It prints the geometry, a ruler of 6-pixel columns, 14 numbered
lines, rings the bell and prints `END`.

| Machine | Expected |
| --- | --- |
| OS3K Dana (system font 6x16) | `api=3 lcd=560x160 rows=10 h=16`; 93-digit ruler across the screen; after scrolling the screen shows `Line 6` to `Line 14` and `END` on the last row; a short inverted flash for the bell; no writes to the Neo LCD registers |
| Neo / Neo2 | `api=-1 lcd=0x0`, 40-digit ruler, the usual Neo terminal with its start-line roll |
