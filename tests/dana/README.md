# OS3K Dana probes

Applets for OS3K Dana, System 3 adapted to the AlphaSmart Dana. They exercise
the Dana-only services of `os3k/os3k_dana.h` (`trap #8`). Build each one with
`make -C tests/dana/<Probe>` and install it with the Dana's applet tools.
They use private-use IDs ([list](../../applets/PRIVATE_IDS.md)). They are not
part of `make all` or of the published applets.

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
| OS3K Dana (system font 6x16) | `api=` 3 or later, `lcd=560x160 rows=10 h=16`; 93-digit ruler across the screen; after scrolling the screen shows `Line 6` to `Line 14` and `END` on the last row; a short inverted flash for the bell; no writes to the Neo LCD registers |
| Neo / Neo2 | `api=-1 lcd=0x0`, 40-digit ruler, the usual Neo terminal with its start-line roll |

## DanaTouchProbe (`0xFF72`)

Runs on focus. Interface 4 services: touch screen, Dana settings and the wall
clock. It prints `api=`, the stored settings (`pen=on|off calibrated=0|1`) and
the date and time, then one line per stylus tap with the calibrated pixel and
the raw ADC sample (`x=.. y=.. raw=..,..`, the first 12 taps). Any key ends it
with `END`. It never writes the settings or the clock.

| Machine | Expected |
| --- | --- |
| OS3K Dana | `api=` 4 or later; taps near the corners give x close to 0 or 559 and y close to 0 or 159 once the screen is calibrated (Dana Setup); with the pen turned off, `pen=off (DANA_E_NO_PEN)` |
| Neo / Neo2 | `api=-1`, `settings=-1`, `clock=-1 (not set)` and no taps: the services return -1 without executing `trap #8` |
