#include "ArchiveFiles.h"
#include "ArchiveCodec.h"
#include "UsbFiles.h"
#include "os3k.h"
#include "os3k_applet_internal.h"

int32_t ArchiveFileEntry(uint16_t app, uint16_t id, uint32_t* entry) {
    if(!entry || !id || id == FILE_ID_CLIPBOARD) {
        return ARCHIVE_FILE_TARGET;
    }
    int32_t previous = FileSetFolder(app, NULL);
    if(previous < 0 && FileSetFolder(app, NULL) != (int32_t)app) {
        return ARCHIVE_FILE_OWNER;
    }
    /* The public read form returns the inline name even with a NULL output
     * buffer. Derive its containing descriptor, without unbinding live mirrors
     * or embedding a firmware-specific RAM folder-table address. */
    uintptr_t name = (uintptr_t)FileAccessName(id, NULL, 0);
    int32_t status = ARCHIVE_FILE_TARGET;
    if(!(name & 1) && name >= 0x434 && name <= 0x80000 - 20) {
        uint32_t address = name - 52;
        const volatile FileInfo_t* file = (const volatile FileInfo_t*)(uintptr_t)address;
        if(file->file_id == id) {
            *entry = address;
            status = 0;
        }
    }
    if(previous >= 0) {
        FileSetFolder(previous, NULL);
    }
    return status;
}

static void PublishFileMetadata(uint32_t address, const ArchiveRecord* record, uint32_t flags,
                                uint16_t tag) {
    /* These are semantic fields in a newly allocated native descriptor. Never
     * transplant its pointer, mirror bindings, ID or historical capacity. */
    volatile FileInfo_t* n = (volatile FileInfo_t*)(uintptr_t)address;
    n->saved_length = record->native.saved;
    n->reserved_length = record->native.reserved;
    n->unknown_1f = record->native.opaque;
    n->flags = flags;
    n->tag = tag;
    for(unsigned i = 0; i < 7; ++i) {
        n->password[i] = record->native.password[i];
    }
    n->length = record->native.length;
    n->position = record->native.position <= n->length ? record->native.position : n->length;
}

int32_t ArchiveFileRestore(ArchiveStore* store, uint32_t address, uint16_t replace,
                           bool removeArchive, ArchiveProgress progress, void* context,
                           uint16_t* restored) {
    if(restored) {
        *restored = 0;
    }
    if(!store || address < store->layout.begin || address >= store->append) {
        return ARCHIVE_RECORD_INVALID;
    }
    ArchiveRecord record;
    int32_t status = ArchiveRecordRead(address, store->limit, &record);
    if(status || record.state != ARCHIVE_LIVE || !ArchiveRecordVerify(&record)) {
        return ARCHIVE_RECORD_INVALID;
    }
    uint32_t app;
    if(!_OS3K_AppletLookupById(record.owner, NULL, &app) || !app) {
        return ARCHIVE_FILE_OWNER;
    }
    int32_t previous = FileSetFolder(app, NULL);
    /* Select twice only for a legitimate initially unselected file folder.
     * An ordinary negative lookup must not be confused with that sentinel. */
    if(previous < 0 && FileSetFolder(app, NULL) != (int32_t)app) {
        return ARCHIVE_FILE_OWNER;
    }
    uint16_t tag = record.native.tag;
    uint32_t flags = record.native.flags & ~2u, oldEntry = 0, reclaimed = 0;
    if(replace) {
        if(ArchiveFileEntry(app, replace, &oldEntry)) {
            status = ARCHIVE_FILE_TARGET;
            goto Finish;
        }
        const FileInfo_t* old = (const FileInfo_t*)(uintptr_t)oldEntry;
        if((old->file_id >> 8) != record.group) {
            status = ARCHIVE_FILE_TARGET;
            goto Finish;
        }
        if(old->reserved_length > old->capacity || old->saved_length > old->capacity) {
            status = ARCHIVE_FILE_TARGET;
            goto Finish;
        }
        reclaimed = old->length > old->reserved_length ? old->length : old->reserved_length;
        tag = old->tag;
        flags |= old->flags & 2u;
    } else if(record.owner == 0xa000 || record.owner == 0xff60) {
        /* AlphaWord/BetaWriter slot tags are provenance, not instructions to
         * steal another document's File 1..8 binding. New copies are unbound. */
        tag = 0xff;
    }
    if(record.group && !FileGetUserName(record.group, NULL)) {
        status = ARCHIVE_FILE_OWNER;
        goto Finish;
    }
    FileClose();
    uint32_t needed =
        record.extent > record.native.reserved ? record.extent : record.native.reserved;
    if(needed < 512) {
        needed = 512;
    }
    uint32_t free = FileGetFreeSpace();
    /* Count only proven retained bytes as replacement space, not capacity
     * slack already included by the native global free query. Recheck after
     * deletion before invoking any allocation fallback. */
    free += reclaimed;
    if(needed > free || free - needed < 2048) {
        status = ARCHIVE_FILE_SPACE;
        goto Finish;
    }
    if(replace && FileDelete(replace) < 0) {
        status = ARCHIVE_FILE_TARGET;
        goto Finish;
    }
    free = FileGetFreeSpace();
    if(needed > free || free - needed < 2048) {
        status = ARCHIVE_FILE_SPACE;
        goto Finish;
    }
    int32_t id = FileCreate(record.group, record.native.name, record.native.reserved, needed);
    if(id <= 0 || id > 65535) {
        status = id < 0 ? id : ARCHIVE_FILE_TARGET;
        goto Finish;
    }
    uint32_t entry;
    if(ArchiveFileEntry(app, id, &entry)) {
        status = ARCHIVE_FILE_TARGET;
        goto Finish;
    }
    FileInfo_t* target = (FileInfo_t*)(uintptr_t)entry;
    /* Let native creation choose the initial fallback when this owner's
     * folder was empty; never import a stale archived current-file flag. */
    if(!replace) {
        flags |= target->flags & 2u;
    }
    if(target->capacity < record.extent || target->data_address < store->layout.ramBase ||
       target->data_address > store->layout.ramTop ||
       target->capacity > store->layout.ramTop - target->data_address) {
        status = ARCHIVE_FILE_TARGET;
        goto Finish;
    }
    target->data_address_mirror = target->length_mirror = 0;
    target->capacity_mirror = target->position_mirror = 0;
    ArchiveDecoder decoder;
    if(!ArchiveDecodeBegin(&decoder, &record)) {
        status = ARCHIVE_RECORD_INVALID;
        goto Finish;
    }
    uint8_t buffer[256] __attribute__((aligned(2)));
    for(uint32_t offset = 0; offset < record.extent;) {
        uint32_t count = record.extent - offset;
        if(count > sizeof buffer) {
            count = sizeof buffer;
        }
        if(!ArchiveDecodeRead(&decoder, buffer, count)) {
            status = ARCHIVE_RECORD_INVALID;
            goto Finish;
        }
        for(unsigned i = 0; i < count; ++i) {
            ((volatile uint8_t*)(uintptr_t)target->data_address)[offset + i] = buffer[i];
        }
        offset += count;
        if(progress) {
            progress(offset, record.extent, context);
        }
    }
    if(ArchiveMemoryCRC(target->data_address, record.extent) != record.checksum) {
        status = FLASH_ENGINE_VERIFY;
        goto Finish;
    }
    PublishFileMetadata(entry, &record, flags, tag);
    if(restored) {
        *restored = id;
    }
    status = removeArchive ? ArchiveStoreDelete(store, address) : 0;
Finish:
    if(previous >= 0) {
        FileSetFolder(previous, NULL);
    }
    return status;
}
