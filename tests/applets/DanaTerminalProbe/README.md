# DanaTerminalProbe

Regression probe for the library's extended-font terminal on OS3K Dana, which
uses the display services of `dana.h` (interface 3) instead of the NEO ST7565
registers.

Runs on focus (no trigger key). It prints the geometry, a ruler as wide as the
terminal, 14 numbered lines, rings the bell and prints `END`.

## Expected results

| Machine | Expected |
| --- | --- |
| OS3K Dana | first line `api=3 lcd=560x160 rows=10 h=16` scrolls away; ruler of 93 digits (`1234567890...`) across the full 560-pixel width; after scrolling the screen ends with `Line 6` ... `Line 14` and `END` on the last row; a short inverted flash for the bell; no write to 0x01000000/0x01008000 |
| NEO / NEO2 | `api=-1 lcd=0x0`, ruler of 40 digits, same lines with the start-line roll |
| AS3000 | System 3 text output (no extended font) |
