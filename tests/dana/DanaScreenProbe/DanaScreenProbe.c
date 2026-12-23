#include "os3k.h"

/*
 * DanaScreenProbe: probe for bold and inverse text (os3k_styled_text.h), the
 * standard screens of os3k_dana_screen.h (interface 6) and the backlight
 * (interface 5). Everything is reached from a menu; esc on the menu ends it.
 */

APPLET_HEADER_BEGIN
    APPLET_ID(0xFF73)
    APPLET_FLAGS(APPLET_FLAG_DANA)
    APPLET_NAME("DanaScreenProbe")
    APPLET_INFO("OS3K Dana screens and text styles probe")
    APPLET_VERSION(BETAWISE_VERSION_MAJOR, BETAWISE_VERSION_MINOR, BETAWISE_VERSION_REVISION)
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

static const char title[] = "Dana Screen Probe";

/* A plain screen: every pixel is where the applet puts it. */
static void ShowStyles(void) {
    static const char sample[] = "The quick brown fox: mw MW 0123";
    uint16_t limit = 264, height, x;

    DanaLcdGetSize(&limit, &height);
    ClearScreen();
    SetCursorMode(CURSOR_MODE_HIDE);
    x = (limit - StyledTextWidth(NULL, title, TEXT_STYLE_BOLD)) / 2;
    DrawStyledText(NULL, x, 0, limit, title, TEXT_STYLE_BOLD);
    for(uint8_t style = TEXT_STYLE_PLAIN; style <= (TEXT_STYLE_BOLD | TEXT_STYLE_INVERSE); ++style) {
        DrawStyledText(NULL, 5, 16 + 16 * (style & 1) + 32 * (style >> 1), limit, sample, style);
    }
    WaitForKey();
}

static void RunProbe(void) {
    static const char* const items[] = {
        "Bold and inverse text", "Message", "Question", "Question before erasing",
        "Progress", "Backlight on or off", "Interface version"};
    char line[64];
    int choice, last = 0;

    do {
        choice = DanaScreenMenu(title, items, sizeof(items) / sizeof(items[0]), last);
        last = choice;
        switch(choice) {
            case 0:
                ShowStyles();
                break;
            case 1:
                DanaScreenMessage(title, "First sentence.", "Second sentence on the same row.");
                break;
            case 2:
                DanaScreenMessage(title, DanaScreenConfirm(title, "Copy the file?", NULL, "copy")
                                         ? "Answer: enter" : "Answer: esc", NULL);
                break;
            case 3:
                DanaScreenMessage(title, DanaScreenConfirmErase(title, "Nothing is erased.",
                                         "This only tests the question.", "erase")
                                         ? "Answer: S" : "Answer: esc", NULL);
                break;
            case 4:
                for(int i = 1; i <= 3; ++i) {
                    sprintf(line, "Step %d of 3...", i);
                    DanaScreenProgress(title, line, NULL);
                    BusyLoop(20000);
                }
                DanaScreenMessage(title, "Done.", NULL);
                break;
            case 5:
                sprintf(line, "backlight=%ld", (long)DanaBacklight(DANA_BACKLIGHT_TOGGLE));
                DanaScreenMessage(title, line, NULL);
                break;
            case 6:
                sprintf(line, "api=%ld", (long)DanaApiVersion());
                DanaScreenMessage(title, line, NULL);
                break;
        }
    } while(choice >= 0);
    DanaScreenProgress(title, "Press Applets to leave.", NULL);
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t* status) {
    (void)param;
    *status = 0;
    if(message == MSG_SETFOCUS) RunProbe();
}
