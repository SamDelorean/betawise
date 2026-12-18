#include "ArchiveUsb.h"
#include "AppletInstall.h"
#include "ArchiveService.h"
#include "AppletWalk.h"
#include "UsbFiles.h"
static ArchiveService g_archiveService;
static AppletWalkState g_cursor;
static uint32_t g_recordCount, g_capacity, g_ordinal, g_lastHandle;
static bool g_ready;
static uint32_t g_required;
static struct {
    char name[ARCHIVE_NAME_BYTES];
    uint32_t size, offset, crc;
} g_upload;

static bool IsExportable(const AppletWalkEntry* item, ArchiveRecord* record) {
    return item->id == ARCHIVE_FILE_KIND &&
           !ArchiveRecordRead(item->address, g_archiveService.store.limit, record) &&
           record->state == ARCHIVE_LIVE && !record->native.password[0];
}

void ArchiveUsbForget(void) {
    g_ready = false;
    g_required = 0;
    g_upload.size = 0;
    g_recordCount = g_capacity = g_ordinal = g_lastHandle = 0;
}

void ArchiveUsbBegin(bool writable) {
    ArchiveUsbForget();
    int32_t status = writable ? ArchiveServiceInspect(&g_archiveService) : ARCHIVE_SETUP_INVALID;
    if((!writable || (status && status != ARCHIVE_SETUP_NEEDED) || !g_archiveService.store.limit) &&
       ArchiveServiceRead(&g_archiveService)) {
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
    g_ready = g_recordCount != 0 || !g_archiveService.store.readOnly;
    AppletWalkBegin(&g_archiveService.store.layout, APPLET_WALK_TAIL, &g_cursor);
}

bool ArchiveUsbReady(void) {
    return g_ready && (g_recordCount || ArchiveUsbWritable());
}

uint32_t ArchiveUsbCount(void) {
    return g_ready ? g_recordCount : 0;
}

uint32_t ArchiveUsbCapacity(void) {
    if(ArchiveUsbWritable())
        return g_archiveService.store.limit - g_archiveService.store.layout.begin;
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
    if(record->codec == ARCHIVE_GZIP) {
        for(unsigned i = 0; i < ARCHIVE_NAME_BYTES; i++) {
            name[i] = UsbFilesMemoryByte(record->address + ARCHIVE_GZIP_NAME + i);
            if(!name[i]) break;
        }
        return;
    }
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

bool ArchiveUsbWritable(void) {
    return g_ready && !g_archiveService.store.readOnly && !AppletInstallEnabled() &&
           !AppletInstallPending();
}

uint32_t ArchiveUsbFree(void) {
    const ArchiveStore* s = &g_archiveService.store;
    if(!ArchiveUsbWritable() || s->dirty || !s->nextSerial) return 0;
    uint32_t free = ArchiveStoreAvailable(s) & ~1u;
    return free >= 160 ? free - 140 : 0;
}

uint32_t ArchiveUsbRequired(void) {
    return g_required;
}

void ArchiveUsbAbort(void) {
    /* Once any bytes reached NOR the store remains dirty. A new session
     * re-inspects the tail and accounts for the orphaned span. */
    g_upload.size = 0;
}

static unsigned Fold(unsigned c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

int32_t ArchiveUsbStart(const char* name, uint32_t size, uint32_t* handle) {
    ArchiveStore* s = &g_archiveService.store;
    if(!ArchiveUsbWritable() || !ArchiveGzipNameValid(name) || size < 20)
        return ARCHIVE_RECORD_INVALID;
    /* Reject name collisions. Replacing a file must never require clearing
     * the old record before we have its verified successor. */
    AppletWalkState walk;
    AppletWalkEntry item;
    AppletWalkBegin(&s->layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&s->layout, &walk, &item)) {
        ArchiveRecord r;
        if(!IsExportable(&item, &r) || r.codec != ARCHIVE_GZIP) continue;
        unsigned i = 0;
        while(name[i] &&
              Fold(name[i]) == Fold(UsbFilesMemoryByte(item.address + ARCHIVE_GZIP_NAME + i)))
            i++;
        if(!name[i] && !UsbFilesMemoryByte(item.address + ARCHIVE_GZIP_NAME + i))
            return ARCHIVE_RECORD_INVALID;
    }
    if(walk.stop == APPLET_WALK_UNSAFE) return ARCHIVE_STORE_CORRUPT;
    if(size > ArchiveUsbFree()) {
        g_required = ArchiveRecordSize(size);
        if(!g_required) g_required = UINT32_MAX;
        return ARCHIVE_STORE_FULL;
    }
    g_required = 0;
    unsigned i = 0;
    do {
        g_upload.name[i] = name[i];
    } while(name[i++]);
    g_upload.offset = 0;
    g_upload.crc = ~0u;
    g_upload.size = size;
    *handle = s->append | ARCHIVE_USB_HANDLE;
    return 0;
}

int32_t ArchiveUsbWrite(const uint8_t* data, uint32_t bytes) {
    ArchiveStore* s = &g_archiveService.store;
    if(!g_upload.size || !bytes || bytes > g_upload.size - g_upload.offset)
        return ARCHIVE_RECORD_INVALID;
    /* The responder flushes 128 bytes at a time, except its final chunk.
     * Reject a bad wrapper before programming even the first byte. */
    if(!g_upload.offset &&
       (bytes < 10 || data[0] != 31 || data[1] != 139 || data[2] != 8 || (data[3] & 224)))
        return ARCHIVE_RECORD_INVALID;
    int32_t status = ArchiveStoreWriteGzip(s, g_upload.size, g_upload.offset, data, bytes);
    if(status) {
        g_upload.size = 0;
        return status;
    }
    for(uint32_t i = 0; i < bytes; i++) {
        if(UsbFilesMemoryByte(s->append + ARCHIVE_HEADER_BYTES + g_upload.offset + i) != data[i]) {
            g_upload.size = 0;
            return FLASH_ENGINE_VERIFY;
        }
        g_upload.crc = ArchiveCRCByte(g_upload.crc, data[i]);
    }
    g_upload.offset += bytes;
    return 0;
}

static void ResetCursor(void) {
    g_lastHandle = g_ordinal = 0;
    AppletWalkBegin(&g_archiveService.store.layout, APPLET_WALK_TAIL, &g_cursor);
}

int32_t ArchiveUsbFinish(void) {
    if(!g_upload.size || g_upload.offset != g_upload.size) return ARCHIVE_RECORD_INVALID;
    int32_t status = ArchiveStorePublishGzip(&g_archiveService.store, g_upload.name, g_upload.size,
                                             ~g_upload.crc);
    g_upload.size = 0;
    if(!status) {
        ++g_recordCount;
        ResetCursor();
    }
    return status;
}

int32_t ArchiveUsbDelete(const ArchiveRecord* r) {
    if(!ArchiveUsbWritable() || r->codec != ARCHIVE_GZIP) return ARCHIVE_STORE_READ_ONLY;
    int32_t status = ArchiveStoreDelete(&g_archiveService.store, r->address);
    if(!status) {
        --g_recordCount;
        ResetCursor();
    }
    return status;
}
