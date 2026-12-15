#include "ArchiveUsb.h"
#include "ArchiveService.h"
#include "AppletWalk.h"
static ArchiveService g_archiveService;
static AppletWalkState g_cursor;
static uint32_t g_recordCount, g_capacity, g_ordinal, g_lastHandle;
static bool g_ready;

static bool IsExportable(const AppletWalkEntry* item, ArchiveRecord* record) {
    return item->id == ARCHIVE_FILE_KIND &&
           !ArchiveRecordRead(item->address, g_archiveService.store.limit, record) &&
           record->state == ARCHIVE_LIVE && !record->native.password[0];
}

void ArchiveUsbForget(void) {
    g_ready = false;
    g_recordCount = g_capacity = g_ordinal = g_lastHandle = 0;
}

void ArchiveUsbBegin(void) {
    ArchiveUsbForget();
    if(ArchiveServiceRead(&g_archiveService)) {
        return;
    }
    AppletWalkState walk;
    AppletWalkEntry item;
    ArchiveRecord record;
    AppletWalkBegin(&g_archiveService.store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&g_archiveService.store.layout, &walk, &item)) {
        if(IsExportable(&item, &record)) {
            ++g_recordCount;
            g_capacity += record.size;
        }
    }
    if(walk.stop == APPLET_WALK_UNSAFE) {
        ArchiveUsbForget();
        return;
    }
    g_ready = g_recordCount != 0;
    AppletWalkBegin(&g_archiveService.store.layout, APPLET_WALK_TAIL, &g_cursor);
}

bool ArchiveUsbReady(void) {
    return g_ready;
}

uint32_t ArchiveUsbCount(void) {
    return g_ready ? g_recordCount : 0;
}

uint32_t ArchiveUsbCapacity(void) {
    return g_ready ? g_capacity : 0;
}

uint32_t ArchiveUsbHandle(uint32_t ordinal) {
    if(!g_ready || ordinal >= g_recordCount) {
        return 0;
    }
    if(g_lastHandle && ordinal + 1 == g_ordinal) {
        return g_lastHandle;
    }
    if(ordinal < g_ordinal) {
        AppletWalkBegin(&g_archiveService.store.layout, APPLET_WALK_TAIL, &g_cursor);
        g_ordinal = 0;
    }
    AppletWalkEntry item;
    ArchiveRecord record;
    while(AppletWalkNext(&g_archiveService.store.layout, &g_cursor, &item)) {
        if(IsExportable(&item, &record)) {
            g_lastHandle = item.address | ARCHIVE_USB_HANDLE;
            if(g_ordinal++ == ordinal) {
                return g_lastHandle;
            }
        }
    }
    return 0;
}

bool ArchiveUsbRecord(uint32_t handle, ArchiveRecord* record) {
    if(!g_ready || !(handle & ARCHIVE_USB_HANDLE) || handle == 0xffffffffu || !record) {
        return false;
    }
    uint32_t address = handle & ~ARCHIVE_USB_HANDLE;
    /* Membership must be established from the native chain. A valid-looking
     * header embedded in a file or past a gap is not an exportable object. */
    AppletWalkState walk;
    AppletWalkEntry item;
    AppletWalkBegin(&g_archiveService.store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&g_archiveService.store.layout, &walk, &item)) {
        if(item.address > address) {
            break;
        }
        if(item.address == address) {
            return IsExportable(&item, record);
        }
    }
    return false;
}

static void WriteHex(char* text, uint32_t value, unsigned digits) {
    const char* alphabet = "0123456789ABCDEF";
    for(unsigned i = 0; i < digits; ++i) {
        text[i] = alphabet[(value >> (4 * (digits - i - 1))) & 15];
    }
}

void ArchiveUsbName(const ArchiveRecord* record, char name[40]) {
    WriteHex(name, record->serial, 8);
    name[8] = '-';
    WriteHex(name + 9, record->owner, 4);
    name[13] = '-';
    unsigned nameLength = 14;
    for(unsigned i = 0; i < 15 && record->native.name[i]; ++i) {
        uint8_t character = record->native.name[i];
        name[nameLength++] = character < 32 || character > 126 || character == '/' ||
                                     character == '\\' || character == ':' || character == '*' ||
                                     character == '?' || character == '"' || character == '<' ||
                                     character == '>' || character == '|'
                                 ? '_'
                                 : character;
    }
    const char* suffix = ".fma";
    while(*suffix) {
        name[nameLength++] = *suffix++;
    }
    name[nameLength] = 0;
}
