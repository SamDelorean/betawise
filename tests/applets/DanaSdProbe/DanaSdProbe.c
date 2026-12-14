#include "os3k.h"
#include "dana.h"

/*
 * DanaSdProbe
 *
 * Regression probe for the OS3K Dana SD services (dana.h, trap #8).
 *
 * Trigger: Ctrl+Cmd+D
 *
 * On OS3K Dana it reports the interface version, mounts the card, counts the
 * entries of the root and of the "backup" folder, shows the first file of the
 * root with its size and first bytes, and unmounts the card.
 *
 * On any other machine (AS3000, NEO, NEO2) the hardware guard must report
 * "Not OS3K Dana" without executing trap #8.
 */

#define PROBE_MAX_ENTRIES 8

APPLET_HEADER_BEGIN
    APPLET_ID(0xFF70)  // private-use ID (registry: 0xFF00-0xFFFE)
    APPLET_NAME("DanaSdProbe")
    APPLET_INFO("OS3K Dana SD services probe")
    APPLET_VERSION(BETAWISE_VERSION_MAJOR, BETAWISE_VERSION_MINOR, BETAWISE_VERSION_REVISION)
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END


static void ShowHome(void)
{
    ClearScreen();
    SetCursorMode(CURSOR_MODE_HIDE);
    PutStringCentered(1, "DanaSdProbe - SD services");
    PutStringCentered(2, "Press Ctrl+Cmd+D");
    PutStringCentered(3, DanaIsPresent() ? "OS3K Dana detected" : "Not OS3K Dana");
}

static void RunProbe(void)
{
    DanaFileInfo_t entries[PROBE_MAX_ENTRIES];
    uint8_t head[8];
    char line[48];
    int32_t version, result, root, backup;
    int i;

    ClearScreen();
    if(!DanaIsPresent()) {
        PutStringCentered(1, "Not OS3K Dana");
        PutStringCentered(2, "trap #8 not called");
        sprintf(line, "DanaSdMount() = %ld", (long)DanaSdMount());
        PutStringCentered(3, line);
        return;
    }

    version = DanaApiVersion();
    result = DanaSdMount();
    sprintf(line, "API v%ld  mount=%ld", (long)version, (long)result);
    PutStringCentered(1, line);
    if(result < 0) {
        return;
    }

    root = DanaSdList("", entries, PROBE_MAX_ENTRIES);
    backup = DanaSdList("backup", entries + 1, PROBE_MAX_ENTRIES - 1);
    sprintf(line, "root=%ld  backup=%ld", (long)root, (long)backup);
    PutStringCentered(2, line);

    root = DanaSdList("", entries, PROBE_MAX_ENTRIES);
    for(i = 0; i < root; i++) {
        if(!(entries[i].attr & DANA_ATTR_DIR)) {
            break;
        }
    }
    if(i < root) {
        sprintf(line, "%.24s %lu", entries[i].name, (unsigned long)entries[i].size);
        PutStringCentered(3, line);
        result = DanaSdRead(&entries[i], 0, head, sizeof(head));
        sprintf(line, "read=%ld %02X %02X %02X %02X", (long)result,
                head[0], head[1], head[2], head[3]);
        PutStringCentered(4, line);
    } else {
        PutStringCentered(3, "no file in root");
    }

    DanaSdUnmount();
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t* status)
{
    KeyMod_e key;

    *status = 0;

    switch(message) {

        case MSG_INIT:
            break;

        case MSG_SETFOCUS:
            ShowHome();
            break;

        case MSG_KEY:
            key = (KeyMod_e)(param & ~KEY_MOD_CAPS_LOCK);

            if(key == (KEY_MOD_CTRL | KEY_MOD_CMD | KEY_D)) {
                RunProbe();
            }
            break;

        default:
            break;
    }
}
