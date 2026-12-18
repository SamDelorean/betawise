#include "ArchiveStore.h"
#include "ArchiveCodec.h"
#include "UsbFiles.h"

static uint16_t Read16(uint32_t address) {
    return (uint16_t)UsbFilesMemoryByte(address) << 8 | UsbFilesMemoryByte(address + 1);
}

static uint32_t Read32(uint32_t address) {
    return (uint32_t)Read16(address) << 16 | Read16(address + 2);
}

static bool ContainsRange(uint32_t begin, uint32_t end, uint32_t address, uint32_t bytes) {
    return address >= begin && address <= end && bytes <= end - address;
}

static uint32_t FindErasedEnd(uint32_t begin, uint32_t end) {
    while(begin + 1 < end) {
#ifdef ARCHIVE_STORE_HOST
        uint16_t word = Read16(begin);
#else
        uint16_t word = *(const volatile uint16_t*)(uintptr_t)begin;
#endif
        if(word != 0xffff) {
            return (word >> 8) != 255 ? begin : begin + 1;
        }
        begin += 2;
    }
    if(begin < end && UsbFilesMemoryByte(begin) == 255) {
        ++begin;
    }
    return begin;
}

static bool IsErased(uint32_t begin, uint32_t end) {
    return FindErasedEnd(begin, end) == end;
}

static uint32_t Available(uint32_t tail, uint32_t cleanEnd, uint32_t limit) {
    uint32_t bytes = cleanEnd - tail;
    /* The next native header must remain FF even when an earlier interrupted
     * payload contains a real applet image. Do not land the chain on it. The
     * erased scratch sector supplies this gate when filling exactly to limit. */
    if(cleanEnd < limit) {
        bytes = bytes > 4 ? bytes - 4 : 0;
    }
    return bytes;
}

uint32_t ArchiveStoreAvailable(const ArchiveStore* store) {
    return store && store->cleanEnd >= store->append
               ? Available(store->append, store->cleanEnd, store->limit)
               : 0;
}

uint32_t ArchiveStorePackedSpace(const ArchiveStore* store, uint32_t tail, uint32_t clearedEnd) {
    if(tail > clearedEnd || clearedEnd > store->limit) {
        return 0;
    }
    /* Cleanup ends at a sector boundary. Bytes beyond that boundary can
     * belong to a disconnected ROM segment and still need a scanner gate. */
    return Available(tail, FindErasedEnd(clearedEnd, store->limit), store->limit);
}

bool ArchiveNativeRead(uint32_t address, uint32_t ramBegin, uint32_t ramEnd, ArchiveRecord* record,
                       uint32_t* data) {
    if(!record || !data || (address & 1) || !ContainsRange(0x400, ramEnd, address, 72)) {
        return false;
    }
    ArchiveNative* native = &record->native;
    native->length = Read32(address + 4);
    native->saved = Read32(address + 8);
    native->capacity = Read32(address + 12);
    native->reserved = Read32(address + 16);
    native->position = Read32(address + 20);
    for(unsigned i = 0; i < 7; ++i) {
        native->password[i] = UsbFilesMemoryByte(address + 24 + i);
    }
    native->opaque = UsbFilesMemoryByte(address + 31);
    native->flags = Read32(address + 32);
    for(unsigned i = 0; i < 16; ++i) {
        native->name[i] = UsbFilesMemoryByte(address + 52 + i);
    }
    native->id = Read16(address + 68);
    native->tag = Read16(address + 70);
    *data = Read32(address);
    record->extent = native->length > native->saved ? native->length : native->saved;
    record->stored = record->extent;
    record->size = ArchiveRecordSize(record->stored);
    record->group = native->id >> 8;
    record->codec = ARCHIVE_RAW;
    record->state = ARCHIVE_LIVE;
    if(native->capacity > ramEnd - ramBegin || record->extent > native->capacity ||
       native->reserved > native->capacity || native->position > native->capacity || !native->id ||
       native->id == 0xcb ||
       (native->capacity && !ContainsRange(ramBegin, ramEnd, *data, native->capacity))) {
        return false;
    }
    bool name = false, password = false;
    for(unsigned i = 0; i < 16; ++i) {
        if(!native->name[i]) {
            name = true;
        }
    }
    for(unsigned i = 0; i < 7; ++i) {
        if(!native->password[i]) {
            password = true;
        }
    }
    return name && password;
}

int32_t ArchiveStoreOpen(ArchiveStore* store, const FlashDevice* device, const AppletLayout* layout,
                         uint32_t limit) {
    if(!store || !device || !layout || FlashEngineValidate(device) || limit < layout->begin ||
       limit > layout->end || layout->begin < device->ownedBegin || limit > device->ownedEnd ||
       (limit & 1) ||
       (limit < layout->end && (layout->end - limit < 4 || Read32(limit) != 0xffffffff))) {
        return FLASH_ENGINE_RANGE;
    }
    *store = (ArchiveStore){0};
    store->device = *device;
    store->layout = *layout;
    store->layout.end = limit;
    store->limit = limit;
    store->nextSerial = 1;
    AppletWalkState walk;
    AppletWalkEntry entry;
    AppletWalkBegin(&store->layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&store->layout, &walk, &entry)) {
        if(entry.id != ARCHIVE_FILE_KIND) {
            continue;
        }
        ArchiveRecord record;
        int32_t status = ArchiveRecordRead(entry.address, limit, &record);
        if(status) {
            ++store->damaged;
            continue;
        }
        if(store->nextSerial && record.serial >= store->nextSerial) {
            store->nextSerial = record.serial == 0xffffffff ? 0 : record.serial + 1;
        }
        if(record.state == ARCHIVE_LIVE) {
            ++store->records;
        } else {
            ++store->deleted;
        }
    }
    if(walk.stop == APPLET_WALK_UNSAFE || walk.cursor > limit) {
        return ARCHIVE_STORE_CORRUPT;
    }
    store->append = walk.cursor;
    store->cleanEnd = FindErasedEnd(store->append, limit);
    store->dirty = store->cleanEnd < limit && ArchiveStoreAvailable(store) < 140;
    return 0;
}

bool ArchiveStoreFind(const ArchiveStore* store, uint32_t ordinal, ArchiveRecord* record) {
    if(!store || !record || ordinal >= store->records) {
        return false;
    }
    AppletWalkState walk;
    AppletWalkEntry entry;
    AppletWalkBegin(&store->layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&store->layout, &walk, &entry)) {
        if(entry.id == ARCHIVE_FILE_KIND &&
           !ArchiveRecordRead(entry.address, store->limit, record) &&
           record->state == ARCHIVE_LIVE && !ordinal--) {
            return true;
        }
    }
    return false;
}
#ifdef ARCHIVE_STORE_HOST
extern int32_t ArchiveStoreHostProgram(const FlashDevice*, uint32_t, const void*, uint32_t);
#define ProgramArchiveBytes ArchiveStoreHostProgram
#else
static int32_t ProgramArchiveBytes(const FlashDevice* device, uint32_t address, const void* bytes,
                                   uint32_t count) {
    uint32_t completed = 0;
    int32_t status = FlashEngineProgram(device, address, bytes, count, 10000000, &completed);
    if(status) {
        return status;
    }
    return completed == count ? 0 : FLASH_ENGINE_VERIFY;
}
#endif
typedef struct {
    ArchiveStore* store;
    ArchiveRecord* record;
    ArchiveProgress progress;
    void* context;
    uint32_t offset, crc;
    int32_t status;
    uint16_t used;
    uint8_t buffer[256] __attribute__((aligned(2)));
} Writer;

static bool FlushPayload(Writer* writer) {
    if(!writer->used) {
        return true;
    }
    uint32_t address =
        writer->record->address + ARCHIVE_HEADER_BYTES + writer->offset - writer->used;
    writer->status =
        ProgramArchiveBytes(&writer->store->device, address, writer->buffer, writer->used);
    if(writer->status) {
        return false;
    }
    writer->used = 0;
    if(writer->progress) {
        writer->progress(writer->offset, writer->record->stored, writer->context);
    }
    return true;
}

static bool EmitPayloadByte(void* context, uint8_t byte) {
    Writer* writer = context;
    if(writer->offset >= writer->record->stored) {
        return false;
    }
    writer->crc = ArchiveCRCByte(writer->crc, byte);
    writer->buffer[writer->used++] = byte;
    ++writer->offset;
    return writer->used < sizeof writer->buffer || FlushPayload(writer);
}

static int32_t Publish(ArchiveStore* store, const ArchiveRecord* record, const uint8_t* header) {
    int32_t status;
    const uint8_t footer[4] __attribute__((aligned(2))) = {0xca, 0xfe, 0xfe, 0xed};
    status = ProgramArchiveBytes(&store->device, record->address + record->size - 4, footer,
                                 sizeof footer);
    if(status) {
        return status;
    }
    if(record->codec != ARCHIVE_GZIP && !ArchiveRecordVerify(record)) {
        return FLASH_ENGINE_VERIFY;
    }
    /* Native magic commits the complete envelope last. A torn magic stops the
     * scanner at the old tail; no later images have been installed behind it. */
    status = ProgramArchiveBytes(&store->device, record->address, header, 4);
    if(status) {
        return status;
    }
    ArchiveRecord check;
    if(ArchiveRecordRead(record->address, store->limit, &check) ||
       check.storedChecksum != record->storedChecksum || check.serial != record->serial ||
       (record->codec != ARCHIVE_GZIP && !ArchiveRecordVerify(&check))) {
        return FLASH_ENGINE_VERIFY;
    }
    store->append += record->size;
    store->records++;
    store->nextSerial = record->serial + 1;
    store->dirty = store->cleanEnd < store->limit && ArchiveStoreAvailable(store) < 140;
    return 0;
}

enum { SIZE_OFFSET = 4, RAM_OFFSET = 8, PREFIX_END = 12 };

uint32_t ArchiveStoreOrphanSize(const ArchiveStore* store) {
    uint32_t tail = store->append;
    uint32_t remaining = store->limit - tail;
    if(!store->dirty || remaining < 140 || store->cleanEnd >= tail + RAM_OFFSET) {
        return 0;
    }
    uint32_t tag = Read32(tail);
    if((tag & 0xc0ffeead) != 0xc0ffeead) {
        return 0;
    }
    /* Programming proceeds in address order. Until a RAM-size byte
     * changes, even a plausible length may be a torn byte or word.
     * Claim only the prefix. The planner checks the rest of the sector. */
    if(tag == UINT32_MAX && Read32(tail + RAM_OFFSET) == UINT32_MAX) {
        return RAM_OFFSET;
    }
    uint32_t size = Read32(tail + SIZE_OFFSET);
    return size >= 140 && !(size & 1) && size <= remaining ? size : 0;
}

int32_t ArchiveStoreWriteGzip(ArchiveStore* store, uint32_t total, uint32_t offset,
                              const uint8_t* data, uint32_t bytes) {
    uint32_t size = ArchiveRecordSize(total);
    if(store->readOnly || !size || size > ArchiveStoreAvailable(store) || !bytes ||
       offset > total || bytes > total - offset || store->dirty != (offset != 0)) {
        return FLASH_ENGINE_RANGE;
    }
    if(!offset) {
        /* Write the native length followed by zero RAM size before any
         * payload. Leave the signature erased until publication. */
        uint8_t prefix[PREFIX_END - SIZE_OFFSET] __attribute__((aligned(2))) = {
            size >> 24, size >> 16, size >> 8, size};
        store->dirty = true;
        int32_t status = ProgramArchiveBytes(&store->device, store->append + SIZE_OFFSET,
                                             prefix, sizeof prefix);
        if(status) {
            return status;
        }
    }
    return ProgramArchiveBytes(&store->device, store->append + ARCHIVE_HEADER_BYTES + offset, data,
                               bytes);
}

int32_t ArchiveStorePublishGzip(ArchiveStore* store, const char* name, uint32_t bytes,
                                uint32_t crc) {
    ArchiveRecord r = {.address = store->append,
                       .serial = store->nextSerial,
                       .state = ARCHIVE_LIVE,
                       .codec = ARCHIVE_GZIP,
                       .stored = bytes,
                       .extent = bytes,
                       .size = ArchiveRecordSize(bytes),
                       .checksum = crc,
                       .storedChecksum = crc};
    uint8_t header[ARCHIVE_HEADER_BYTES] __attribute__((aligned(2)));
    if(store->readOnly || !store->dirty || r.size > ArchiveStoreAvailable(store) ||
       Read32(r.address + SIZE_OFFSET) != r.size || Read32(r.address + RAM_OFFSET) ||
       !ArchiveGzipHeader(header, &r, name)) {
        return ARCHIVE_RECORD_INVALID;
    }
    int32_t status = ProgramArchiveBytes(&store->device, r.address + PREFIX_END,
                                         header + PREFIX_END, sizeof header - PREFIX_END);
    if(status) {
        return status;
    }
    return Publish(store, &r, header);
}

int32_t ArchiveStoreBackup(ArchiveStore* store, uint16_t owner, uint32_t nativeEntry,
                           ArchiveProgress progress, void* context, uint32_t* published) {
    if(published) {
        *published = 0;
    }
    if(!store || !owner) {
        return ARCHIVE_STORE_SOURCE;
    }
    if(store->readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    store->required = 0;
    ArchiveRecord record = {0};
    uint32_t data;
    record.address = store->append;
    record.owner = owner;
    record.serial = store->nextSerial;
    if(!store->nextSerial || !ArchiveNativeRead(nativeEntry, store->layout.ramBase,
                                                store->layout.ramTop, &record, &data)) {
        return ARCHIVE_STORE_SOURCE;
    }
#ifndef ARCHIVE_STORE_HOST
    uint32_t stack;
    __asm__ volatile("move.l %%sp,%0" : "=d"(stack) : : "cc");
    /* The tree and 1 KiB matcher overlap during frequency collection. */
    if(store->device.ramEnd < 0x2800 || stack < store->device.ramEnd - 0x2800 + 3800 + 128 + 768) {
        return FLASH_ENGINE_RANGE;
    }
#endif
    ArchiveEncoding encoding;
    if(!ArchiveCodecPrepare(data, record.extent, &encoding)) {
        return ARCHIVE_STORE_SOURCE;
    }
    record.codec = encoding.codec;
    record.stored = encoding.stored;
    record.checksum = encoding.checksum;
    record.storedChecksum = encoding.storedChecksum;
    record.size = ArchiveRecordSize(record.stored);
    store->required = record.size;
    if(store->dirty) {
        return ARCHIVE_STORE_DIRTY;
    }
    if(!ContainsRange(store->layout.begin, store->limit, record.address, record.size)) {
        return ARCHIVE_STORE_FULL;
    }
    if(record.size > ArchiveStoreAvailable(store)) {
        return ARCHIVE_STORE_DIRTY;
    }
    if(!IsErased(record.address, record.address + record.size)) {
        store->dirty = true;
        return ARCHIVE_STORE_DIRTY;
    }
    uint8_t header[ARCHIVE_HEADER_BYTES] __attribute__((aligned(2)));
    if(!ArchiveRecordBuild(header, &record)) {
        return ARCHIVE_STORE_SOURCE;
    }
    int32_t status = 0;
    store->dirty = true;
    /* Keep the signature erased until the body has been verified. */
    status = ProgramArchiveBytes(&store->device, record.address + 4, header + 4, sizeof header - 4);
    if(status) {
        return status;
    }
    Writer writer = {.store = store,
                     .record = &record,
                     .progress = progress,
                     .context = context,
                     .crc = 0xffffffff};
    if(!ArchiveCodecEmit(data, record.extent, &encoding, EmitPayloadByte, &writer) ||
       !FlushPayload(&writer)) {
        return writer.status ? writer.status : FLASH_ENGINE_VERIFY;
    }
    if(writer.offset != record.stored || ~writer.crc != record.storedChecksum) {
        return FLASH_ENGINE_VERIFY;
    }
    status = Publish(store, &record, header);
    if(status) return status;
    if(published) {
        *published = record.address;
    }
    if(progress) {
        progress(record.stored, record.stored, context);
    }
    return 0;
}

int32_t ArchiveStoreDelete(ArchiveStore* store, uint32_t address) {
    if(!store || address < store->layout.begin || address >= store->append) {
        return FLASH_ENGINE_RANGE;
    }
    if(store->readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    ArchiveRecord record;
    int32_t status = ArchiveRecordRead(address, store->limit, &record);
    if(status) {
        return status;
    }
    if(record.state == ARCHIVE_DELETED) {
        return 0;
    }
    uint8_t state = ARCHIVE_DELETED;
    status = ProgramArchiveBytes(&store->device, address + 0x1f, &state, 1);
    if(status) {
        return status;
    }
    if(ArchiveRecordRead(address, store->limit, &record) || record.state != ARCHIVE_DELETED) {
        return FLASH_ENGINE_VERIFY;
    }
    if(store->records) {
        --store->records;
    }
    ++store->deleted;
    return 0;
}
