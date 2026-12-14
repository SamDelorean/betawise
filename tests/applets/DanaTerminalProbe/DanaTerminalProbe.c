#include "os3k.h"
#include "dana.h"

/*
 * DanaTerminalProbe
 *
 * Regression probe for the library's extended-font terminal (putchar/puts on
 * stdout) on OS3K Dana, where it uses the display services of dana.h
 * (interface 3) instead of the NEO ST7565 registers.
 *
 * On focus it prints the screen geometry, a ruler as wide as the terminal,
 * PROBE_LINES numbered lines (more than fit, so the terminal must scroll),
 * rings the bell ('\a', a short inverted flash on Dana) and prints "END".
 *
 * On a NEO the same output uses the start-line roll; on an AS3000 it falls
 * back to System 3 text output.
 */

#define PROBE_LINES 14

APPLET_HEADER_BEGIN
    APPLET_ID(0xFF71)  // private-use ID (registry: 0xFF00-0xFFFE)
    APPLET_NAME("DanaTerminalProbe")
    APPLET_INFO("OS3K Dana terminal probe")
    APPLET_VERSION(BETAWISE_VERSION_MAJOR, BETAWISE_VERSION_MINOR, BETAWISE_VERSION_REVISION)
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

static void RunProbe(void)
{
    uint16_t width = 0, height = 0;
    uint32_t rows = 0, row_height = 0;
    char line[64];
    int i, cols;
    char digit;

    ClearScreen();
    DanaLcdGetSize(&width, &height);
    CallSysInt(0, SYS_INT_GET_ROW_COUNT, &rows);
    CallSysInt(0, SYS_INT_GET_ROW_HEIGHT, &row_height);
    sprintf(line, "api=%ld lcd=%dx%d rows=%ld h=%ld\n",
            (long)DanaApiVersion(), (int)width, (int)height, (long)rows, (long)row_height);
    puts(line);

    // Ruler: one digit per column, as wide as the screen in 6-pixel cells.
    // (16-bit unsigned division: no libgcc helper needed.)
    cols = width ? (uint16_t)width / 6 : 40;
    digit = '1';
    for(i = 1; i <= cols; i++) {
        putchar(digit);
        digit = digit == '9' ? '0' : digit + 1;
    }
    putchar('\n');

    for(i = 1; i <= PROBE_LINES; i++) {
        sprintf(line, "Line %d\n", i);
        puts(line);
    }
    putchar('\a');
    puts("END");
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t* status)
{
    *status = 0;

    switch(message) {
        case MSG_SETFOCUS:
            RunProbe();
            break;

        default:
            break;
    }
}
