#include "ArchiveUI.h"
#include "ArchiveService.h"
#include "ArchiveFiles.h"
#include "Compaction.h"
#include "os3k.h"
#include "os3k_applet_internal.h"
static ArchiveService g_archiveService;
static const bool* g_browserActive;
static uint32_t g_focusEpoch, g_expectedEpoch;

void ArchiveUIReset(void) {
    ++g_focusEpoch;
}

uint32_t ArchiveUIEpoch(void) {
    return g_focusEpoch;
}

static bool HasFocus(void) {
    return g_expectedEpoch == g_focusEpoch && (!g_browserActive || *g_browserActive);
}

static void DrawTextRow(uint8_t row, const char* text) {
    SetCursor(row, 1, CURSOR_MODE_HIDE);
    PutString(text);
}

static void PaintNotice(const FontHeader_t* font, SmallListItem item, uint16_t y, bool selected,
                        void* context) {
    (void)selected;
    const char* const* lines = context;
    SmallListText(font, 6, y, 258, lines[item]);
}

static bool ShowNotice(const char* title, const char* first, const char* second, bool confirm) {
    const char* footer = confirm ? "Enter:confirm  Esc:cancel" : "Any key:back";
    if(SmallListAvailable()) {
        const char* lines[] = {first, second};
        SmallListView view = {title, footer, PaintNotice, lines, NULL, 2};
        SmallListState state = {SMALL_LIST_NO_CHOICE, 0, 0};
        SmallListDraw(&view, &state);
    } else {
        ClearScreen();
        DrawTextRow(1, title);
        DrawTextRow(2, first);
        DrawTextRow(3, second);
        DrawTextRow(4, footer);
    }
    KeyMod_e key;
    do {
        key = WaitForKey();
    } while(HasFocus() && (key & KEY_MOD_KEY_UP));
    return HasFocus() && (!confirm || (key & 255) == KEY_ENTER);
}

static void ShowArchiveError(int32_t status) {
    const char* text = "Archive operation failed";
    switch(status) {
    case BOOTSTRAP_POWER_UNKNOWN:
        text = "Cannot verify battery voltage";
        break;
    case BOOTSTRAP_POWER_LOW:
        text = "Low power. Use charged batteries";
        break;
    case BOOTSTRAP_INCOMPATIBLE:
        text = "Incompatible recovery bootstrap";
        break;
    case BOOTSTRAP_EXHAUSTED:
        text = "No free recovery upgrade slots";
        break;
    case ARCHIVE_STORE_FULL:
        text = "Out of space! Delete archived files.";
        break;
    case ARCHIVE_STORE_DIRTY:
        text = "Flash tail needs compaction";
        break;
    case ARCHIVE_SETUP_SPACE:
        text = "Not enough free recovery workspace";
        break;
    case ARCHIVE_SETUP_OVERLAP:
        text = "Reserved recovery space was changed";
        break;
    case ARCHIVE_FILE_SPACE:
        text = "Not enough file RAM to restore";
        break;
    case ARCHIVE_FILE_TARGET:
        text = "RAM file unavailable or name taken";
        break;
    case ARCHIVE_FILE_TEXT:
        text = "Cannot convert gzip text";
        break;
    case ARCHIVE_FILE_TAG:
        text = "Owner tag is already in use";
        break;
    case ARCHIVE_FILE_OWNER:
        text = "Install the owning applet first";
        break;
    case ARCHIVE_RECORD_INVALID:
        text = "Archive checksum or metadata error";
        break;
    case ARCHIVE_STORE_CORRUPT:
        text = "Applet chain needs recovery";
        break;
    }
    if(HasFocus()) {
        ShowNotice(text, "Existing archive copies are retained", "", false);
    }
}

static void UpdateProgress(uint32_t done, uint32_t total, void* context) {
    (void)context;
    ProgressBar(4, done, total ? total : 1);
}

static void BeginProgress(const char* title) {
    ClearScreen();
    DrawTextRow(1, title);
    DrawTextRow(2, "Please wait...");
    DrawTextRow(3, "Do not turn off or remove batteries");
    UpdateProgress(0, 1, NULL);
}

static bool ConfirmFlashWrite(const char* title, const char* effect) {
    int32_t power = BootstrapPowerCheck();
    if(power) {
        ShowArchiveError(power);
        return false;
    }
    /* The ROM reports capacity consumed using the sample just validated above. */
    uint32_t used = GetBatteryDischargePercent();
    if(used > 100) {
        ShowArchiveError(BOOTSTRAP_POWER_UNKNOWN);
        return false;
    }
    char line[41] __attribute__((aligned(2))), number[12] __attribute__((aligned(2)));
    strcpy(line, "Battery ");
    FormatInt32(100 - used, 10, number);
    strcat(line, number);
    strcat(line, "% left. Keep power on");
    return ShowNotice(title, effect, line, true);
}

static bool EnsureArchiveReady(bool recovery) {
    int32_t status = ArchiveServiceInspect(&g_archiveService);
    if(status == ARCHIVE_SETUP_CLEANUP) {
        if(!ConfirmFlashWrite("Clean recovery workspace?", "Erase reserved scratch sector.")) {
            return false;
        }
        BeginProgress("Cleaning workspace");
        status = ArchiveServiceCleanup(&g_archiveService);
    }
    if(!status || (!recovery && status == ARCHIVE_SETUP_NEEDED)) {
        return true;
    }
    if(status != ARCHIVE_SETUP_NEEDED && status != ARCHIVE_SETUP_PENDING &&
       status != ARCHIVE_SETUP_UPGRADE) {
        ShowArchiveError(status);
        return false;
    }
    bool upgrade = status == ARCHIVE_SETUP_UPGRADE;
    if(!ConfirmFlashWrite(upgrade ? "Update recovery?" : "Install recovery?",
                          "Permanent change. Back up files first.")) {
        return false;
    }
    char title[40] __attribute__((aligned(2))), number[12] __attribute__((aligned(2)));
    strcpy(title, "Reserve ");
    FormatInt32((g_archiveService.workspace.end - g_archiveService.workspace.scratch) / 1024, 10,
                number);
    strcat(title, number);
    strcat(title, " KiB recovery workspace");
    if(!ShowNotice(title, "Manager erase/compact deletes backups",
                   "Do not turn off or remove batteries", true)) {
        return false;
    }
    BeginProgress(upgrade ? "Updating recovery" : "Installing recovery");
    status = ArchiveServiceInstall(&g_archiveService);
    if(status) {
        ShowArchiveError(status);
        return false;
    }
    return true;
}

/* Keep the sector plan on a separate stack frame: ordinary list drawing and
 * file codecs do not need to reserve it. Preparation is entirely read-only. */
static __attribute__((noinline)) void ConfirmCompaction(uint32_t required) {
    Compaction plan;
    int32_t status = CompactionPrepare(&plan, &g_archiveService);
    if(required && (status == COMPACTION_NOTHING || (!status && required > plan.freeBytes))) {
        ShowArchiveError(ARCHIVE_STORE_FULL);
        return;
    }
    if(status == COMPACTION_NOTHING) {
        ShowNotice("Nothing to compact", "No reclaimable flash space", "", false);
        return;
    }
    if(status) {
        ShowArchiveError(status);
        return;
    }
    /* Do not install a permanent hook for a retry that cannot fit. */
    if(required && !EnsureArchiveReady(true)) {
        return;
    }
    bool repairOnly = !plan.changed;
    const DwnRecord* move = plan.record.sample == DWN_RECYCLE ? &plan.next : &plan.record;
    const char* effect = move->oldEnd & DWN_KEEP_RAM
                             ? "Warm restart. Applets stay in place."
                             : "Apps restart. Undo and clipboard clear.";
    if(!ConfirmFlashWrite(repairOnly ? "Repair recovery record?" : "Compact applets and archive?",
                          repairOnly ? "Warm restart. Applets stay in place." : effect)) {
        return;
    }
    BeginProgress("Preparing flash recovery");
    status = CompactionPublish(&plan, UpdateProgress, NULL);
    if(status) {
        ShowArchiveError(status);
        return;
    }
    CompactionStart(&g_archiveService);
}

static bool AuthorizeRecord(const ArchiveRecord* record) {
    if(!record->native.password[0] || !FileGetPasswordProtection()) {
        return true;
    }
    char password[8] __attribute__((aligned(2))) = {0};
    uint8_t length = 0;
    const Key_e exits[] __attribute__((aligned(2))) = {KEY_ENTER, KEY_ESC, KEY_NONE};
    ClearScreen();
    DrawTextRow(1, "Archived file password");
    SetCursor(2, 1, CURSOR_MODE_SHOW);
    uint8_t key = TextBox(password, &length, 6, exits, true);
    if(!HasFocus()) {
        return false;
    }
    SetCursorMode(CURSOR_MODE_HIDE);
    if(key != KEY_ENTER) {
        return false;
    }
    password[length] = 0;
    bool match = true;
    for(unsigned i = 0; i < 7; ++i) {
        unsigned enteredChar = toupper((unsigned char)password[i]);
        unsigned storedChar = toupper((unsigned char)record->native.password[i]);
        if(enteredChar != storedChar) {
            match = false;
            break;
        }
        if(!enteredChar) {
            break;
        }
    }
    if(match || FileCheckMasterPassword(password)) {
        return true;
    }
    ShowNotice("Incorrect password", "Archive was not changed", "", false);
    return false;
}

static void BackupFile(uint16_t applet, uint16_t id, bool move, const bool* active) {
    g_browserActive = active;
    g_expectedEpoch = g_focusEpoch;
    if(!HasFocus() || !EnsureArchiveReady(false)) {
        return;
    }
    uint16_t owner = AppletGetId(applet);
    uint32_t entry;
    if(!owner || ArchiveFileEntry(applet, id, &entry)) {
        ShowArchiveError(ARCHIVE_STORE_SOURCE);
        return;
    }
    if(FileGetPasswordProtection()) {
        uint16_t resolved = 0;
        bool authorized = FilePromptPassword(id, 0, 1, 0, 0, &resolved);
        if(!HasFocus() || !authorized || resolved != id) {
            return;
        }
    }
    char name[16] __attribute__((aligned(2)));
    if(!FileAccessName(id, name, 0)) {
        return;
    }
    name[15] = 0;
    if(!ShowNotice(move ? "Archive selected file?" : "Back up selected file?", name,
                   move ? "Remove RAM copy after verification" : "Keep the RAM copy", true)) {
        return;
    }
    BeginProgress(move ? "Archiving file" : "Backing up file");
    uint32_t published = 0;
    int32_t status =
        ArchiveStoreBackup(&g_archiveService.store, owner, entry, UpdateProgress, NULL, &published);
    if(status == ARCHIVE_STORE_FULL || status == ARCHIVE_STORE_DIRTY) {
        ConfirmCompaction(g_archiveService.store.required);
        return;
    }
    if(status) {
        ShowArchiveError(status);
        return;
    }
    if(move && FileDelete(id) < 0) {
        ShowNotice("Archive verified", "RAM deletion failed; both copies kept", "", false);
    }
}

static uint32_t g_archivePage;

static void GetOwnerName(uint16_t owner, char* name) {
    if(!owner) {
        strcpy(name, "gzip");
        return;
    }
    uint32_t app;
    if(_OS3K_AppletLookupById(owner, NULL, &app) && AppletGetName(app, name)) {
        name[36] = 0;
        return;
    }
    strcpy(name, "App ");
    char number[12] __attribute__((aligned(2)));
    FormatInt32(owner, 16, number);
    strcat(name, number);
}

static void FormatRecordLabel(uint32_t ordinal, char* text) {
    ArchiveRecord r;
    if(!ArchiveStoreFind(&g_archiveService.store, ordinal, &r)) {
        strcpy(text, "Unreadable archive");
        return;
    }
    char number[12] __attribute__((aligned(2))), owner[38] __attribute__((aligned(2)));
    GetOwnerName(r.owner, owner);
    owner[10] = 0;
    strcpy(text, "#");
    FormatInt32(r.serial, 10, number);
    strcat(text, number);
    strcat(text, " ");
    strcat(text, owner);
    strcat(text, ": ");
    strcat(text, r.native.name);
    strcat(text, "  ");
    FormatInt32(r.native.length, 10, number);
    strcat(text, number);
    strcat(text, "B");
    if(r.native.password[0]) {
        strcat(text, " *");
    }
}

static void PaintRecord(const FontHeader_t* font, SmallListItem item, uint16_t y, bool selected,
                        void* context) {
    (void)selected;
    (void)context;
    char text[64] __attribute__((aligned(2)));
    FormatRecordLabel(g_archivePage + item, text);
    SmallListText(font, 6, y, 258, text);
}

static uint16_t PageCount(void) {
    uint32_t count = g_archiveService.store.records - g_archivePage;
    return count > 250 ? 250 : count;
}

static void DrawArchive(const SmallListState* state) {
    if(SmallListAvailable()) {
        const char* lines[] = {"No archived files", ""};
        SmallListView view = {"Archive: all applets",
                              "Enter:restore R:unarc D:del L/R:page Esc",
                              PaintRecord,
                              NULL,
                              NULL,
                              PageCount()};
        if(!g_archiveService.store.records) {
            view.draw_row = PaintNotice;
            view.context = lines;
            view.count = 1;
        }
        SmallListDraw(&view, state);
    } else {
        ClearScreen();
        DrawTextRow(1, "Archive: all applets");
        if(g_archiveService.store.records) {
            ArchiveRecord record;
            char text[64] __attribute__((aligned(2))), number[12] __attribute__((aligned(2))),
                owner[38] __attribute__((aligned(2)));
            if(ArchiveStoreFind(&g_archiveService.store, g_archivePage + state->choice, &record)) {
                GetOwnerName(record.owner, owner);
                owner[17] = 0;
                strcpy(text, "Archive: ");
                strcat(text, owner);
                DrawTextRow(1, text);
                strcpy(text, record.native.name);
                if(record.native.password[0]) {
                    strcat(text, " *");
                }
                DrawTextRow(2, text);
                DrawTextRow(3, "Version ");
                FormatInt32(record.serial, 10, number);
                PutString(number);
                PutString("  ");
                FormatInt32(record.native.length, 10, number);
                PutString(number);
                PutString("B");
                FormatInt32(g_archivePage + state->choice + 1, 10, number);
                strcpy(text, number);
                strcat(text, "/");
                FormatInt32(g_archiveService.store.records, 10, number);
                strcat(text, number);
                strcat(text, " L/R:page");
                DrawTextRow(4, text);
            }
        } else {
            DrawTextRow(2, "No archived files");
        }
        const char* const help[] = {"Enter:restore", "R:unarchive", "D:delete", "Esc:back"};
        for(unsigned i = 0; i < 4; ++i) {
            SetCursor(i + 1, 28, CURSOR_MODE_HIDE);
            PutString(help[i]);
        }
    }
}

static uint16_t FindReplacement(const ArchiveRecord* record) {
    uint32_t app;
    if(!_OS3K_AppletLookupById(record->owner, NULL, &app)) {
        return 0;
    }
    int32_t previous = FileSetFolder(app, NULL);
    uint16_t found = 0;
    for(uint32_t low = 1; low < 252; ++low) {
        uint16_t id = (uint16_t)record->group << 8 | low;
        char name[16] __attribute__((aligned(2)));
        if(id != FILE_ID_CLIPBOARD && FileAccessName(id, name, 0) &&
           !strcmp(name, record->native.name)) {
            found = id;
            break;
        }
    }
    if(previous >= 0) {
        FileSetFolder(previous, NULL);
    }
    return found;
}

static void RestoreRecord(uint32_t ordinal, bool move) {
    ArchiveRecord record;
    if(!ArchiveStoreFind(&g_archiveService.store, ordinal, &record) || !AuthorizeRecord(&record)) {
        return;
    }
    uint16_t replace = record.codec == ARCHIVE_GZIP ? 0 : FindReplacement(&record);
    if(replace) {
        uint32_t app;
        _OS3K_AppletLookupById(record.owner, NULL, &app);
        int32_t previous = FileSetFolder(app, NULL);
        uint16_t resolved = 0;
        bool authorized =
            !FileGetPasswordProtection() || FilePromptPassword(replace, 0, 1, 0, 0, &resolved);
        if(!HasFocus()) {
            return;
        }
        if(previous >= 0) {
            FileSetFolder(previous, NULL);
        }
        if(!authorized || (FileGetPasswordProtection() && resolved != replace)) {
            return;
        }
        if(!ShowNotice("Replace RAM file?", record.native.name, "Old RAM copy is removed first",
                       true)) {
            return;
        }
    } else if(!ShowNotice(
                  move ? "Unarchive selected file?" : "Restore a RAM copy?", record.native.name,
                  move ? "Remove archive after verification" : "Keep the archive copy", true)) {
        return;
    }
    BeginProgress("Restoring archived file");
    uint16_t restored;
    int32_t status = ArchiveFileRestore(&g_archiveService.store, record.address, replace, move,
                                        UpdateProgress, NULL, &restored);
    if(status) {
        ShowArchiveError(status);
    }
}

static void BrowseArchive(const bool* active) {
    g_browserActive = active;
    g_expectedEpoch = g_focusEpoch;
    if(!HasFocus() || !EnsureArchiveReady(false)) {
        return;
    }
    g_archivePage = 0;
    SmallListState state;
    SmallListBeginIndexed(&state, 0, PageCount(), SMALL_LIST_ROWS);
    while(HasFocus()) {
        DrawArchive(&state);
        KeyMod_e key = WaitForKey();
        if(!HasFocus()) {
            break;
        }
        if(key & KEY_MOD_KEY_UP) {
            continue;
        }
        SmallListAction action = SmallListDecode(MSG_KEY, key);
        if(action == SMALL_LIST_CANCEL) {
            break;
        }
        if(action == SMALL_LIST_LEFT && g_archivePage) {
            g_archivePage -= 250;
            SmallListBeginIndexed(&state, 0, PageCount(), SMALL_LIST_ROWS);
            continue;
        }
        if(action == SMALL_LIST_RIGHT && g_archivePage + 250 < g_archiveService.store.records) {
            g_archivePage += 250;
            SmallListBeginIndexed(&state, 0, PageCount(), SMALL_LIST_ROWS);
            continue;
        }
        if(g_archiveService.store.records && !(key & (KEY_MOD_CTRL | KEY_MOD_CMD | KEY_MOD_ALT))) {
            if(action == SMALL_LIST_ACCEPT || (key & 255) == KEY_R) {
                RestoreRecord(g_archivePage + state.choice, (key & 255) == KEY_R);
            } else if((key & 255) == KEY_D) {
                ArchiveRecord record;
                if(ArchiveStoreFind(&g_archiveService.store, g_archivePage + state.choice,
                                    &record) &&
                   AuthorizeRecord(&record) &&
                   ShowNotice("Delete archive copy?", record.native.name,
                              "Space is reclaimed by compaction", true)) {
                    BeginProgress("Deleting archive copy");
                    int32_t status = ArchiveStoreDelete(&g_archiveService.store, record.address);
                    if(status) {
                        ShowArchiveError(status);
                    }
                }
            }
        }
        if(g_archivePage >= g_archiveService.store.records) {
            g_archivePage = g_archiveService.store.records
                                ? ((g_archiveService.store.records - 1) / 250) * 250
                                : 0;
        }
        uint16_t count = PageCount();
        if(!count || state.choice >= count || state.top >= count) {
            SmallListBeginIndexed(&state, count ? count - 1 : 0, count, SMALL_LIST_ROWS);
        } else {
            SmallListNavigateIndexed(&state, action, count, SMALL_LIST_ROWS);
        }
    }
    g_browserActive = NULL;
}

static void GetArchiveSpace(char* text, uint32_t* freeBytes, uint32_t* totalBytes) {
    g_browserActive = NULL;
    g_expectedEpoch = g_focusEpoch;
    if(freeBytes) {
        *freeBytes = UINT32_MAX;
    }
    if(totalBytes) {
        *totalBytes = UINT32_MAX;
    }
    int32_t status = ArchiveServiceInspect(&g_archiveService);
    strcpy(text, "Archive: ");
    if(status == ARCHIVE_SETUP_SPACE) {
        strcat(text, "not configured");
        return;
    }
    if(status && status != ARCHIVE_SETUP_NEEDED) {
        strcat(text, "unavailable");
        return;
    }
    char number[12] __attribute__((aligned(2)));
    FormatInt32(g_archiveService.store.records, 10, number);
    strcat(text, number);
    strcat(text, " files; shared flash");
    if(freeBytes) {
        *freeBytes =
            g_archiveService.store.dirty ? 0 : ArchiveStoreAvailable(&g_archiveService.store);
    }
    if(totalBytes) {
        *totalBytes = g_archiveService.store.limit - g_archiveService.store.layout.begin;
    }
}

/* Restore a suspended caller's epoch as well as its borrowed active flag.
 * A nested focus change must not make an older modal operation current again. */
void ArchiveUIBackup(uint16_t app, uint16_t id, bool move, const bool* active) {
    const bool* previous = g_browserActive;
    uint32_t expected = g_expectedEpoch;
    BackupFile(app, id, move, active);
    g_browserActive = previous;
    g_expectedEpoch = expected;
}

void ArchiveUIBrowse(const bool* active) {
    const bool* previous = g_browserActive;
    uint32_t expected = g_expectedEpoch;
    BrowseArchive(active);
    g_browserActive = previous;
    g_expectedEpoch = expected;
}

void ArchiveUIInfo(char* text, uint32_t* freeBytes, uint32_t* totalBytes) {
    const bool* previous = g_browserActive;
    uint32_t expected = g_expectedEpoch;
    GetArchiveSpace(text, freeBytes, totalBytes);
    g_browserActive = previous;
    g_expectedEpoch = expected;
}

void ArchiveUICompact(const bool* active, uint32_t required) {
    const bool* previous = g_browserActive;
    uint32_t expected = g_expectedEpoch;
    g_browserActive = active;
    g_expectedEpoch = g_focusEpoch;
    if(HasFocus() && EnsureArchiveReady(!required)) {
        ConfirmCompaction(required);
    }
    g_browserActive = previous;
    g_expectedEpoch = expected;
}

bool ArchiveUIAppletMode(const bool* active) {
    const bool* previous = g_browserActive;
    uint32_t expected = g_expectedEpoch;
    g_browserActive = active;
    g_expectedEpoch = g_focusEpoch;
    bool allowed = HasFocus() &&
                   ShowNotice("Enable applet installation?", "Direct flash; do not turn off",
                              "Apps restart; undo/clipboard cleared", true) &&
                   EnsureArchiveReady(true);
    allowed = allowed && HasFocus();
    g_browserActive = previous;
    g_expectedEpoch = expected;
    return allowed;
}
