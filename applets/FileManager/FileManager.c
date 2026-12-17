#include "Platform.h"
#include "os3k.h"
#include "Usb.h"
#include "Space.h"
#include "ArchiveUI.h"
#include "AppletInstall.h"
#include "ArchiveUsb.h"
#if FM_HARDWARE != 1 && FM_HARDWARE != 2
#error File Manager requires an AS3000 or Neo target
#endif
static SpaceInfo g_space;

APPLET_HEADER_BEGIN
    APPLET_ID(FILE_MANAGER_ID)
    APPLET_NAME("File Manager")
    APPLET_INFO("Browse and manage applet files")
    /* Allow selecting an empty folder, including USB uploads into our own. */
#if FM_HARDWARE == 2
    APPLET_FLAGS(0x40 | APPLET_FLAG_NEO_REQUIRED)
#else
    APPLET_FLAGS(0x40)
#endif
    APPLET_VERSION(0, 1, "a")
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

static struct {
    uint32_t folder, scanCursor;
    uint16_t ids[255], count;
    SmallListState fileList;
    uint8_t applets[31], appletCount;
    SmallListState appletList;
    bool files, active, smallList;
} g_state;

/* A flag-only one-shot wakes the ROM idle dispatcher between scan slices.
 * No ISR calls into applet code, and no label buffers are retained. */
static TimerId_t g_scanTimer;
static volatile uint8_t g_scanDue;
static bool g_scanArmed, g_modal;

static void CancelScanTimer(void) {
    if(g_scanArmed) TimerCancel(g_scanTimer);
    g_scanArmed = false;
    g_scanDue = 0;
}

static void ScheduleScan(void) {
    if(g_scanArmed || g_modal || !g_state.active || !g_state.files ||
       g_state.scanCursor > 65535) return;
    g_scanDue = 0;
    g_scanArmed = TimerStart(3, &g_scanDue, NULL, &g_scanTimer) == TIMER_OK;
}

static void DrawRow(uint8_t r, const char* text) {
    SetCursor(r, 1, CURSOR_MODE_HIDE);
    PutString(text);
}

static void HexText(uint16_t value, char* text) {
    const char digits[] = "0123456789ABCDEF";
    unsigned i;
    for(i = 0; i < 4; ++i) text[i] = digits[(value >> (12 - 4*i)) & 15];
    text[4] = 0;
}

static void DrawHex(uint16_t value) {
    char text[5];
    HexText(value, text);
    PutString(text);
}

static bool ReadListRow(uint16_t index, char* label, void* context) {
    (void)context;
    if(!g_state.files) {
        if(index >= g_state.appletCount) return false;
        return AppletGetName(g_state.applets[index], label);
    }
    if(!g_state.count) {
        strcpy(label, g_state.scanCursor <= 65535 ? "Scanning..." : "No files");
        return true;
    }
    if(index >= g_state.count) return false;
    uint16_t id = g_state.ids[index];
    if(!FileAccessName(id, label, 0)) return false;
    label[15] = 0;
    char number[12], hex[5];
    uint16_t tag = 0;
    if(FormatInt32(FileQuerySize(id), 10, number)) {
        strcat(label, "  ");
        strcat(label, number);
        strcat(label, "B");
    }
    HexText(id, hex);
    strcat(label, " ID:");
    strcat(label, hex);
    if(FileAccessTag(id, 0, &tag) == 0) {
        HexText(tag, hex);
        strcat(label, " Tag:");
        strcat(label, hex);
    }
    return true;
}

static void PaintListRow(const FontHeader_t* font, SmallListItem item,
                         uint16_t y, bool selected, void* context) {
    (void)selected;
    char label[SMALL_LIST_LABEL_SIZE] __attribute__((aligned(2)));
    label[0] = 0;
    if(ReadListRow(item, label, context)) {
        label[sizeof label - 1] = 0;
        SmallListText(font, 6, y, 258, label);
    }
}

static void DrawSmallBrowser(void) {
    char title[38] __attribute__((aligned(2)));
    const char* footer = "Enter:files U:USB V:arc C:compact I:space";
    strcpy(title, "File Manager: applets");
    unsigned count = g_state.appletCount;
    const SmallListState* state = &g_state.appletList;
    if(g_state.files) {
        AppletGetName(g_state.folder, title);
        title[36] = 0;
        count = g_state.count ? g_state.count : 1;
        state = &g_state.fileList;
        footer = "R:name M:move D:del A:arc B:backup V:stored";
    }
    SmallListView view = { title, footer, PaintListRow, NULL, NULL, count };
    SmallListDraw(&view, state);
}

/* Four help rows at the right leave the last content row available. */
static void DrawBrowserHelp(void) {
    const char* const applets[] = {"Enter:files", "U:USB V:arc", "C:compact", "I:space Esc"};
    const char* const files[] = {"R:name B:bk", "M:move A:arc", "D:del V:arc", "I:space C:cl"};
    for(unsigned row = 0; row < 4; ++row) {
        SetCursor(row + 1, 29, CURSOR_MODE_HIDE);
        PutString(g_state.files ? files[row] : applets[row]);
    }
}

static void RedrawScreen(void) {
    if(g_state.smallList) {
        DrawSmallBrowser();
        return;
    }
    /* Keep ROM output and compiler-generated aggregate stores word-aligned.
     * A 37-byte initialized array generated MOVE.L to an odd stack address. */
    char name[38] __attribute__((aligned(2)));
    name[0] = 0;
    ClearScreen();
    if(!g_state.files) {
        DrawRow(1, "File Manager: applets");
        if(g_state.appletCount) {
            AppletGetName(g_state.applets[g_state.appletList.choice], name);
            name[27] = 0;
            DrawRow(2, name);
        } else DrawRow(2, "No installed applets");
        DrawBrowserHelp();
        return;
    }
    AppletGetName(g_state.folder, name);
    name[27] = 0;
    DrawRow(1, name);
    if(g_state.count) {
        uint16_t id = g_state.ids[g_state.fileList.choice], tag = 0;
        char number[12];
        name[0] = 0;
        FileAccessName(id, name, 0);
        name[15] = 0;
        DrawRow(2, name);
        DrawRow(3, "ID:");
        DrawHex(id);
        PutString(" Tag:");
        if(FileAccessTag(id, 0, &tag) == 0) DrawHex(tag);
        PutString(" ");
        if(FormatInt32(FileQuerySize(id), 10, number)) PutString(number);
        PutString("B");
    } else DrawRow(2, g_state.scanCursor <= 65535 ? "Scanning..." : "No files");
    DrawBrowserHelp();
}

static void RefreshFiles(void) {
    g_state.count = 0;
    g_state.fileList = (SmallListState){ SMALL_LIST_NO_CHOICE, SMALL_LIST_NO_CHOICE, 0 };
    g_state.scanCursor = 1;
    CancelScanTimer();
    ScheduleScan();
}

static void PaintStatusRow(const FontHeader_t* font, SmallListItem item,
                           uint16_t y, bool selected, void* context) {
    (void)selected;
    const char* const* lines = context;
    SmallListText(font, 6, y, 258, lines[item]);
}

static uint32_t UsbSpaceRequest(void) {
    return AppletInstallEnabled() ? AppletInstallRequired() : ArchiveUsbRequired();
}

static const char* UsbStatusText(void) {
    if(AppletInstallPending()) {
        return "Applet verified; Esc restarts apps";
    }
    if(UsbSpaceRequest()) {
        return "Flash full. Esc for options";
    }
    if(AppletInstallEnabled()) {
        return "Applets ON; install restarts apps";
    }
    return UsbRawEnabled() ? "UTF-8 text; raw export ON" : "UTF-8 text; raw export off";
}

static void DrawUsbScreen(bool ptp, bool writable, bool changed) {
    uint32_t done, total;
    if(AppletInstallProgress(&done, &total)) {
        ClearScreen();
        DrawRow(1, "Receiving applet");
        DrawRow(2, "Do not turn off or remove batteries");
        DrawRow(3, "Apps restart; files are kept");
        ProgressBar(4, done, total);
        return;
    }
    if(g_state.smallList) {
        const char* lines[] = {changed    ? "Mode changed: reconnect USB"
                               : writable ? "Read/write: connect USB now"
                                          : "Read only: connect USB now",
                               UsbStatusText()};
        SmallListView view = {
            ptp ? (writable ? "PTP file transfer (read/write)" : "PTP file transfer (read only)")
                : (writable ? "MTP file transfer (read/write)" : "MTP file transfer (read only)"),
            ptp ? "M:MTP R/W:access X:raw A:apps Esc:files"
                : "P:PTP R/W:access X:raw A:apps Esc:files",
            PaintStatusRow,
            lines,
            NULL,
            2};
        SmallListState state __attribute__((aligned(2))) = { SMALL_LIST_NO_CHOICE, 0, 0 };
        SmallListDraw(&view, &state);
        return;
    }
    ClearScreen();
    DrawRow(1, ptp ? "PTP file transfer" : "MTP file transfer");
    PutString(writable ? " (read/write)" : " (read only)");
    DrawRow(2, changed ? "Mode changed: reconnect USB" :
               writable ? "Read/write: connect USB now" : "Read only: connect USB now");
    DrawRow(3, UsbStatusText());
    DrawRow(4, ptp ? "M:MTP R/W:access X:raw A:apps Esc:files"
                   : "P:PTP R/W:access X:raw A:apps Esc:files");
}

static void RunUsb(bool automatic) {
    KeyMod_e key;
    bool ptp = false, writable = true, pendingShown = false, fullShown = false;
    uint32_t progressDone = UINT32_MAX;
    int32_t errorShown = 0;
    if(!UsbStart(ptp, writable)) {
        /* Unsupported hardware keeps the ordinary browser on focus. */
        if(!automatic) DisplayMessage(UsbErrorMessage());
        return;
    }
    CancelScanTimer();
    DrawUsbScreen(ptp, writable, false);
    /* Own the foreground loop before cable attachment: the ROM's outer event
     * pump must not enter its keyboard/Manager USB loop. Other IRQs still run. */
    while(UsbActive()) {
        UsbPoll();
        if(AppletInstallPending() && UsbTransferDrained()) {
            break;
        }
        uint32_t done, total;
        if(AppletInstallProgress(&done, &total) && done != progressDone) {
            DrawUsbScreen(ptp, writable, false);
            progressDone = done;
        }
        if(AppletInstallLastError() != errorShown) {
            errorShown = AppletInstallLastError();
            if(errorShown) {
                ClearScreen();
                DrawRow(1, "Applet rejected; files are kept");
                DrawRow(2, "Esc:files; retry a valid applet");
            }
        }
        if(AppletInstallPending() && !pendingShown) {
            DrawUsbScreen(ptp, writable, false);
            pendingShown = true;
        }
        if((UsbSpaceRequest() != 0) != fullShown) {
            DrawUsbScreen(ptp, writable, false);
            fullShown = !fullShown;
        }
        ScanKeyboard();
        key = GetKey(false);
        if(key & KEY_MOD_KEY_UP) continue;
        key &= 255;
        if(key == KEY_ESC) break;
        if(AppletInstallPending()) {
            continue;
        }
        if(key == KEY_A) {
            UsbStop();
            bool enable = !AppletInstallEnabled();
            if(!enable || ArchiveUIAppletMode(&g_state.active)) {
                int32_t status = AppletInstallEnable(enable);
                if(status < 0) {
                    DisplayMessage("Applet mode unavailable");
                }
            }
            if(!g_state.active) {
                return;
            }
            if(!UsbStart(ptp, writable)) {
                break;
            }
            DrawUsbScreen(ptp, writable, true);
            continue;
        }
        if((key == KEY_P && !ptp) || (key == KEY_M && ptp) ||
           (key == KEY_R && writable) || (key == KEY_W && !writable) || key == KEY_X) {
            /* A personality/access change ends the old session. Reconnection
             * makes the host discard cached descriptors and object handles. */
            UsbStop();
            if(key == KEY_P || key == KEY_M) ptp = key == KEY_P;
            else if(key == KEY_X) UsbSetRawEnabled(!UsbRawEnabled());
            else writable = key == KEY_W;
            if(!UsbStart(ptp, writable)) {
                DisplayMessage(UsbErrorMessage());
                break;
            }
            DrawUsbScreen(ptp, writable, true);
        }
    }
    UsbStop();
    if(AppletInstallPending()) {
        AppletInstallRestart();
    }
    uint32_t required = UsbSpaceRequest();
    if(required) {
        ArchiveUICompact(&g_state.active, required);
    }
    if(g_state.files) RefreshFiles();
}

/* The public API has no enumeration call. Probe exact IDs incrementally,
 * without assuming a byte partition or touching the global clipboard alias. */
static void ScanFiles(void) {
    unsigned n;
    uint16_t oldCount = g_state.count;
    for(n = 0; n < 128 && g_state.scanCursor <= 65535; ++n, ++g_state.scanCursor) {
        uint16_t id = (uint16_t)g_state.scanCursor;
        if(id != FILE_ID_CLIPBOARD && !(id >= 0xFC && id <= 0xFF) &&
           FileResolveId(id & 255, id >> 8) == id) {
            if(g_state.count == 255) {
                g_state.scanCursor = 65536;
                break;
            }
            g_state.ids[g_state.count++] = id;
        }
    }
    if(!oldCount && g_state.count) g_state.fileList = (SmallListState){ 0 };
    if(oldCount != g_state.count || g_state.scanCursor == 65536) RedrawScreen();
}

static void SpaceLine(char* line, const char* label, uint32_t available, uint32_t total,
                      bool known) {
    strcpy(line, label);
    if(!known) {
        strcat(line, "?");
        return;
    }
    char number[12] __attribute__((aligned(2)));
    FormatInt32(available, 10, number);
    strcat(line, number);
    strcat(line, " / ");
    FormatInt32(total, 10, number);
    strcat(line, number);
}

static void ShowSpace(void) {
    SpaceRead(&g_space);
    char archive[64] __attribute__((aligned(2)));
    uint32_t available, total;
    ArchiveUIInfo(archive, &available, &total);
    if(available != UINT32_MAX && total != UINT32_MAX) {
        g_space.romFree = available;
        g_space.romTotal = total;
        g_space.romKnown = true;
    }

    char ram[64] __attribute__((aligned(2))), rom[64] __attribute__((aligned(2)));
    SpaceLine(ram, "File RAM free: ", g_space.ramFree, g_space.ramTotal, g_space.ramKnown);
    SpaceLine(rom, "Applet flash free: ", g_space.romFree, g_space.romTotal, g_space.romKnown);
    if(g_state.smallList) {
        const char* lines[] = {ram, rom, archive};
        SmallListView view = {
            "Available / total (bytes)", "Any key:back", PaintStatusRow, lines, NULL, 3};
        SmallListState state __attribute__((aligned(2))) = {SMALL_LIST_NO_CHOICE, 0, 0};
        SmallListDraw(&view, &state);
    } else {
        ClearScreen();
        DrawRow(1, "Free / total bytes (any key:back)");
        DrawRow(2, ram);
        DrawRow(3, rom);
        DrawRow(4, archive);
    }
    WaitForKey();
}

static bool AuthorizeFile(uint16_t id) {
    uint32_t epoch = ArchiveUIEpoch();
    uint16_t resolved = 0;
    if(!FileGetPasswordProtection()) return true;
    return FilePromptPassword(id, 0, 1, 0, 0, &resolved) && resolved == id && g_state.active &&
           epoch == ArchiveUIEpoch();
}

static bool ConfirmAction(const char* title) {
    uint32_t epoch = ArchiveUIEpoch();
    KeyMod_e key;
    ClearScreen();
    DrawRow(1, title);
    DrawRow(3, "Enter:confirm  Esc:cancel");
    do {
        key = WaitForKey();
    } while(g_state.active && epoch == ArchiveUIEpoch() && (key & KEY_MOD_KEY_UP));
    return g_state.active && epoch == ArchiveUIEpoch() && (key & 255) == KEY_ENTER;
}

static void RenameFile(uint16_t id) {
    uint32_t epoch = ArchiveUIEpoch();
    char name[16] __attribute__((aligned(2))) = {0};
    uint8_t length;
    const Key_e exits[] __attribute__((aligned(2))) = {KEY_ENTER, KEY_ESC, KEY_NONE};
    if(!AuthorizeFile(id) || !FileAccessName(id, name, 0)) return;
    name[15] = 0;
    length = strlen(name);
    ClearScreen();
    DrawRow(1, "Rename (15 characters)");
    SetCursor(2, 1, CURSOR_MODE_SHOW);
    uint8_t key = TextBox(name, &length, 15, exits, false);
    if(!g_state.active || epoch != ArchiveUIEpoch()) {
        return;
    }
    if(key == KEY_ENTER && length) {
        name[length] = 0;
        if(!FileAccessName(id, name, 1)) DisplayMessage("Rename failed");
    }
    SetCursorMode(CURSOR_MODE_HIDE);
}

static uint32_t DestinationAt(unsigned choice, char* label) {
    unsigned found = 0;
    for(unsigned i = 0; i < g_state.appletCount; ++i) {
        unsigned app = g_state.applets[i];
        if(app == g_state.folder) continue;
        char name[38] __attribute__((aligned(2)));
        if(!AppletGetName(app, name)) continue;
        if(found++ == choice) {
            if(label) {
                name[36] = 0;
                strcpy(label, name);
            }
            return app;
        }
    }
    return 0;
}

static void PaintDestinationRow(const FontHeader_t* font, SmallListItem item,
                                uint16_t y, bool selected, void* context) {
    (void)selected;
    (void)context;
    char label[38] __attribute__((aligned(2)));
    if(DestinationAt(item, label)) SmallListText(font, 6, y, 258, label);
}

static uint32_t SelectSmallDestination(void) {
    unsigned count = 0;
    while(DestinationAt(count, NULL)) ++count;
    if(!count) return 0;
    SmallListView view = { "Move to applet", "Enter:move  Esc:cancel",
                           PaintDestinationRow, NULL, NULL, count };
    SmallListState state;
    SmallListBeginIndexed(&state, 0, count, SMALL_LIST_ROWS);
    while(g_state.active) {
        SmallListDraw(&view, &state);
        KeyMod_e key;
        do {
            ScanKeyboard();
            key = GetKey(true);
        } while(key == KEY_NONE);
        SmallListAction action = SmallListDecode(MSG_KEY, key);
        if(action == SMALL_LIST_CANCEL) return 0;
        if(action == SMALL_LIST_ACCEPT) return DestinationAt(state.choice, NULL);
        SmallListNavigateIndexed(&state, action, count, SMALL_LIST_ROWS);
    }
    return 0;
}

static uint32_t __attribute__((noinline)) SelectLegacyDestination(void) {
    /* Keep labels alive: DialogAddItem retains pointers. */
    char names[31][38] __attribute__((aligned(2)));
    unsigned i, count = 0;
    ClearScreen();
    DrawRow(1, "Move to applet:");
    DialogInit(true, 2, 4, 33);
    for(i = 0; i < g_state.appletCount; ++i) {
        uint32_t index = g_state.applets[i];
        if(index != g_state.folder && AppletGetName(index, names[count])) {
            names[count][32] = 0;
            DialogAddItem(names[count], strlen(names[count]), ' ', index,
                          KEY_NONE, (size_t)-1);
            ++count;
        }
    }
    if(!count) return 0;
    DialogAddExitKey(KEY_ENTER);
    DialogAddExitKey(KEY_ESC);
    DialogSetChoice(1);
    DialogDraw();
    if((DialogRun() & 255) != KEY_ENTER) return 0;
    return DialogGetChoiceId();
}

static uint32_t SelectDestination(void) {
    return g_state.smallList ? SelectSmallDestination() : SelectLegacyDestination();
}

/* A move copies logical bytes, verifies them, then removes the source.
 * No RAM/ROM addresses or clipboard storage are borrowed across allocations. */
static void MoveFile(uint16_t id) {
    uint32_t epoch = ArchiveUIEpoch();
    uint32_t source = g_state.folder, target, offset = 0;
    int32_t length, position, created = -1;
    uint16_t tag;
    char name[16], password[7];
    uint8_t buffer[128], verify[128];
    const char* error = "Move failed; source retained";
    if(!AuthorizeFile(id)) return;
    /* Flag meanings and linked/editor state are not sufficiently understood
     * to transplant such files into an unrelated applet. */
    if(FileTestFlags(id, 0x0D) != 0) {
        DisplayMessage("Special file: move unsupported");
        return;
    }
    length = FileQuerySize(id);
    position = FileTell(id);
    if(length < 0 || position < 0 || !FileAccessName(id, name, 0) ||
       FileAccessTag(id, 0, &tag) < 0 || FileAccessPassword(id, password, 1) < 0)
        return;
    name[15] = password[6] = 0;
    target = SelectDestination();
    if(!g_state.active || epoch != ArchiveUIEpoch()) {
        return;
    }
    if(!target || !ConfirmAction("Move logical contents?")) return;
    if(FileSetFolder(target, NULL) < 0) goto finish;
    /* A duplicate tag can change which record the receiving applet opens. */
    if(FileFindByTag(tag) >= 0) {
        error = "Tag exists in destination";
        goto finish;
    }
    created = FileCreate(0, name, 0, length);
    if(created < 0) goto finish;
    if(FileAccessTag(created, tag, NULL) < 0 ||
       FileAccessPassword(created, password, 0) < 0) goto rollback;
    while(offset < (uint32_t)length) {
        uint32_t chunk = (uint32_t)length - offset;
        if(chunk > sizeof buffer) chunk = sizeof buffer;
        if(FileSetFolder(source, NULL) < 0 ||
           FileSeek(id, offset, FILE_SEEK_START) != (int32_t)offset ||
           FileReadBuffer(id, buffer, chunk) != (int32_t)chunk) goto rollback;
        if(FileSetFolder(target, NULL) < 0 ||
           FileWriteBuffer(created, buffer, chunk, FILE_WRITE_APPEND) != (int32_t)chunk ||
           FileSeek(created, offset, FILE_SEEK_START) != (int32_t)offset ||
           FileReadBuffer(created, verify, chunk) != (int32_t)chunk ||
           memcmp(buffer, verify, chunk)) goto rollback;
        offset += chunk;
    }
    if(FileQuerySize(created) != length ||
       FileSeek(created, position, FILE_SEEK_START) != position) goto rollback;
    if(FileSetFolder(source, NULL) < 0) goto finish;
    if(FileDelete(id) < 0) {
        error = "Copied; source delete failed";
        goto finish;
    }
    error = NULL;
    goto finish;
rollback:
    if(FileSetFolder(target, NULL) < 0 || FileDelete(created) < 0)
        error = "Source kept; partial copy remains";
finish:
    FileSetFolder(source, NULL);
    if(error) {
        FileSeek(id, position, FILE_SEEK_START);
        DisplayMessage(error);
    }
    RefreshFiles();
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t* status) {
    int32_t previous;
    unsigned i;
    *status = 0;
    /* Return is translated to MSG_CHAR on AS3000; navigation keys use MSG_KEY. */
    if(message == MSG_CHAR && (param == '\r' || param == '\n')) {
        message = MSG_KEY;
        param = KEY_ENTER;
    }
    if(message == MSG_SETFOCUS) {
        ArchiveUIReset();
        /* The AS3000 header cannot exclude Neo. Refuse a mismatched image
         * before touching USB, starting timers or accepting file actions. */
        uint32_t hardware = 0;
        if(!CallSysInt(0, SYS_INT_GET_HW_LEVEL, &hardware) || !FM_SUPPORTS(hardware)) {
            g_state.active = false;
            ClearScreen();
            SetCursor(1, 1, CURSOR_MODE_HIDE);
            PutString("File Manager hardware mismatch");
            return;
        }
        bool recovered = UsbRecover();
        g_modal = false;
        g_state.smallList = SmallListAvailable();
        g_state.active = true;
        g_state.files = false;
        g_state.appletCount = 0;
        for(i = 1; i < 32; ++i) {
            char name[38] __attribute__((aligned(2)));
            if(AppletGetName(i, name)) g_state.applets[g_state.appletCount++] = i;
        }
        SmallListBeginIndexed(&g_state.appletList, 0, g_state.appletCount, SMALL_LIST_ROWS);
        RedrawScreen();
        if(recovered && g_state.active) {
            RunUsb(true);
        }
        RedrawScreen();
        return;
    }
    if(message == MSG_KILLFOCUS) {
        ArchiveUIReset();
        CancelScanTimer();
        UsbStop();
        if(AppletInstallPending()) {
            AppletInstallRestart();
        }
        g_state.active = false;
        return;
    }
    if(!g_state.active || g_modal) return;
    uint32_t epoch = ArchiveUIEpoch();
    if(message == MSG_CHAR && (param == 'u' || param == 'U')) {
        RunUsb(false);
        RedrawScreen();
        return;
    }
    if(message == MSG_CHAR && (param == 'c' || param == 'C')) {
        CancelScanTimer();
        UsbStop();
        g_modal = true;
        ArchiveUICompact(&g_state.active, 0);
        if(!g_state.active || epoch != ArchiveUIEpoch()) {
            return;
        }
        g_modal = false;
        ScheduleScan();
        RedrawScreen();
        return;
    }
    if(message == MSG_CHAR && (param == 'v' || param == 'V')) {
        CancelScanTimer();
        g_modal = true;
        ArchiveUIBrowse(&g_state.active);
        if(!g_state.active || epoch != ArchiveUIEpoch()) {
            return;
        }
        if(g_state.files) {
            RefreshFiles();
        }
        g_modal = false;
        ScheduleScan();
        if(g_state.active) {
            RedrawScreen();
        }
        return;
    }
    if(message == MSG_CHAR && (param == 'i' || param == 'I')) {
        previous = g_state.files ? FileSetFolder(g_state.folder, NULL) : -1;
        CancelScanTimer();
        g_modal = true;
        ShowSpace();
        if(!g_state.active || epoch != ArchiveUIEpoch()) {
            return;
        }
        g_modal = false;
        ScheduleScan();
        RedrawScreen();
        if(previous >= 0) {
            FileSetFolder(previous, NULL);
        }
        return;
    }
    if(!g_state.files) {
        if(message != MSG_KEY || (param & KEY_MOD_KEY_UP)) return;
        SmallListAction action = SmallListDecode(message, param);
        SmallListNavigateIndexed(&g_state.appletList, action, g_state.appletCount, SMALL_LIST_ROWS);
        if(action == SMALL_LIST_ACCEPT && g_state.appletCount) {
            g_state.folder = g_state.applets[g_state.appletList.choice];
            g_state.files = true;
            RefreshFiles();
        }
        /* Draw files only inside the selected folder below. */
        if(!g_state.files) {
            RedrawScreen();
            return;
        }
    }
    previous = FileSetFolder(g_state.folder, NULL);
    if(previous < 0) {
        g_state.files = false;
        DisplayMessage("Folder unavailable");
        return;
    }
    if(message == MSG_IDLE && g_state.scanCursor <= 65535) {
        CancelScanTimer();
        ScanFiles();
        ScheduleScan();
    }
    if(message == MSG_KEY && !(param & KEY_MOD_KEY_UP)) {
        SmallListAction action = SmallListDecode(message, param);
        SmallListNavigateIndexed(&g_state.fileList, action, g_state.count, SMALL_LIST_ROWS);
        if(action == SMALL_LIST_CANCEL) {
            g_state.files = false;
            CancelScanTimer();
        }
    }
    if(message == MSG_CHAR && g_state.count) {
        CancelScanTimer();
        g_modal = true;
        uint16_t id = g_state.ids[g_state.fileList.choice];
        switch(param) {
            case 'r':
            case 'R':
                RenameFile(id);
                break;
            case 'm':
            case 'M':
                MoveFile(id);
                break;
            case 'a':
            case 'A':
            case 'b':
            case 'B':
                ArchiveUIBackup(g_state.folder, id, param == 'a' || param == 'A', &g_state.active);
                if(!g_state.active || epoch != ArchiveUIEpoch()) {
                    return;
                }
                RefreshFiles();
                break;
            case 'd':
            case 'D':
                if(AuthorizeFile(id) && ConfirmAction("Delete selected file?")) {
                    if(FileDelete(id) < 0)
                        DisplayMessage("Delete failed");
                    RefreshFiles();
                }
                break;
        }
    }
    if(!g_state.active || epoch != ArchiveUIEpoch()) {
        return;
    }
    g_modal = false;
    ScheduleScan();
    if(message != MSG_IDLE) RedrawScreen();
    FileSetFolder(previous, NULL);
}
