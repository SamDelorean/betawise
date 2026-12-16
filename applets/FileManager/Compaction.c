#include "Compaction.h"
#include "ArchiveFiles.h"
#include "ArchiveCodec.h"
#include "UsbFiles.h"
#include "os3k.h"
#include "os3k_applet_internal.h"

static uint16_t Read16(uint32_t a) {
    return (uint16_t)UsbFilesMemoryByte(a) << 8 | UsbFilesMemoryByte(a + 1);
}

static uint32_t Read32(uint32_t a) {
    return (uint32_t)Read16(a) << 16 | Read16(a + 2);
}

static bool ShouldKeep(const AppletWalkEntry* entry, uint32_t end) {
    if(entry->live) {
        return true;
    }
    if(entry->id == ARCHIVE_FILE_KIND) {
        ArchiveRecord record;
        return ArchiveRecordRead(entry->address, end, &record) || record.state != ARCHIVE_DELETED;
    }
    /* Future private formats remain opaque and preserved. Ordinary removed
     * applets are the other reclaimable extents. */
    return entry->id >= 0xf100 && entry->id <= 0xf1ff;
}

typedef bool (*Mapping)(void*, const AppletWalkEntry*, uint32_t);

static bool WalkRecords(Compaction* plan, Mapping mapping, void* context) {
    AppletWalkState state;
    AppletWalkEntry entry;
    AppletWalkBegin(&plan->service->store.layout, APPLET_WALK_TAIL, &state);
    uint32_t next = plan->service->store.layout.begin;
    while(AppletWalkNext(&plan->service->store.layout, &state, &entry)) {
        if(ShouldKeep(&entry, plan->service->store.limit)) {
            if(next > entry.address || entry.size > plan->service->store.limit - next ||
               !mapping(context, &entry, next)) {
                return false;
            }
            next += entry.size;
        }
    }
    return state.stop != APPLET_WALK_UNSAFE && state.cursor == plan->oldTail &&
           next == plan->newTail;
}

static bool BuildCatalog(void* context, const AppletWalkEntry* entry, uint32_t next) {
    Compaction* plan = context;
    if(entry->live) {
        for(unsigned i = 0; i < plan->image.catalogCount; ++i) {
            if(!(plan->catalogMapped & (1u << i)) && plan->catalog[i].address == entry->address &&
               plan->catalog[i].id == entry->id) {
                plan->catalog[i].address = next;
                plan->catalogMapped |= 1u << i;
                break;
            }
        }
    }
    plan->newTail = next + entry->size;
    return true;
}

typedef struct {
    Compaction* plan;
    JournalSink sink;
    void* output;
    bool compute, has;
    RecoveryPart pending;
    uint32_t partStep, index, current, position, crc;
} Parts;

static void ExpectedByte(Parts* parts, uint8_t byte) {
    RecoveryStep* step = &parts->plan->steps[parts->current];
    parts->crc = ArchiveCRCByte(parts->crc, byte);
    if(UsbFilesMemoryByte(step->target + parts->position) != byte) {
        step->applied = 0xffffffff;
    }
    ++parts->position;
}

static void FinishSector(Parts* parts) {
    RecoveryStep* step = &parts->plan->steps[parts->current];
    while(parts->position < step->length) {
        ExpectedByte(parts, 255);
    }
    step->checksum = ~parts->crc;
    step->prepared = step->applied;
    if(step->applied) {
        ++parts->plan->changed;
    }
    ++parts->current;
    parts->position = 0;
    parts->crc = 0xffffffff;
    if(parts->current < parts->plan->image.stepCount) {
        parts->plan->steps[parts->current].first = parts->index;
    }
}

static bool FlushFragment(Parts* parts) {
    if(!parts->has) {
        return true;
    }
    if(parts->index >= RECOVERY_MAX_PARTS) {
        return false;
    }
    if(parts->compute) {
        while(parts->current < parts->partStep) {
            FinishSector(parts);
        }
        RecoveryStep* step = &parts->plan->steps[parts->current];
        ++step->count;
        while(parts->position < parts->pending.offset) {
            ExpectedByte(parts, 255);
        }
        for(uint32_t i = 0; i < parts->pending.length; ++i) {
            ExpectedByte(parts, UsbFilesMemoryByte(parts->pending.source + i));
        }
    } else if(!ArchiveJournalWords(&parts->pending, sizeof parts->pending, parts->sink,
                                   parts->output)) {
        return false;
    }
    ++parts->index;
    parts->has = false;
    return true;
}

static bool AddFragment(Parts* parts, uint32_t source, uint32_t destination, uint32_t length) {
    for(unsigned i = 0; length && i < parts->plan->image.stepCount; ++i) {
        const RecoveryStep* step = &parts->plan->steps[i];
        if(destination >= step->target + step->length) {
            continue;
        }
        if(destination < step->target) {
            return false;
        }
        uint32_t n = step->target + step->length - destination;
        if(n > length) {
            n = length;
        }
        uint32_t offset = destination - step->target;
        if(parts->has && parts->partStep == i &&
           parts->pending.source + parts->pending.length == source &&
           parts->pending.offset + parts->pending.length == offset) {
            parts->pending.length += n;
        } else {
            if(!FlushFragment(parts)) {
                return false;
            }
            parts->pending = (RecoveryPart){source, offset, n};
            parts->partStep = i;
            parts->has = true;
        }
        destination += n;
        source += n;
        length -= n;
    }
    return !length;
}

static bool MapFragment(void* context, const AppletWalkEntry* entry, uint32_t next) {
    return AddFragment(context, entry->address, next, entry->size);
}

static bool GenerateParts(Compaction* plan, bool compute, JournalSink sink, void* context) {
    Parts parts = {
        .plan = plan, .compute = compute, .sink = sink, .output = context, .crc = 0xffffffff};
    if(!WalkRecords(plan, MapFragment, &parts)) {
        return false;
    }
    uint32_t end = plan->steps[plan->image.stepCount - 1].target +
                   plan->steps[plan->image.stepCount - 1].length;
    /* Preserve unowned trailing bytes at their original absolute addresses. */
    if(plan->dirtyEnd < end &&
       !AddFragment(&parts, plan->dirtyEnd, plan->dirtyEnd, end - plan->dirtyEnd)) {
        return false;
    }
    if(!FlushFragment(&parts)) {
        return false;
    }
    if(compute) {
        while(parts.current < plan->image.stepCount) {
            FinishSector(&parts);
        }
        plan->image.partCount = parts.index;
        return true;
    }
    return parts.index == plan->image.partCount;
}

typedef struct {
    uint32_t table[32];
    uint8_t count[32], next[32];
} Folders;

static bool FolderMatches(ArchiveService* service, uint32_t metadataEnd, unsigned app,
                          uint32_t table, uint16_t count) {
    if(!count) {
        return true; /* resource/empty applets need no file-folder selection */
    }
    if(!Read32(service->firmware.directory + app * 4)) {
        return true; /* orphaned files remain opaque */
    }
    int32_t previous = FileSetFolder(app, NULL);
    if(previous < 0) {
        return false;
    }
    bool valid = true;
    uint32_t found = 0, ordinary = 0;
    for(unsigned i = 0; i < count; ++i) {
        if(Read16(table + i * 72 + 68) != FILE_ID_CLIPBOARD) {
            ++ordinary;
        }
    }
    for(unsigned group = 0; valid && group < 256; ++group) {
        for(unsigned low = 1; low < 252; ++low) {
            uint16_t id = (uint16_t)group << 8 | low;
            if(id == FILE_ID_CLIPBOARD) {
                continue;
            }
            uintptr_t name = (uintptr_t)FileAccessName(id, NULL, 0);
            if(name < 52 || name > metadataEnd - 20 || Read16(name + 16) != id) {
                break;
            }
            uint32_t descriptor = name - 52;
            if(descriptor < table || (descriptor - table) % 72 ||
               (descriptor - table) / 72 >= count) {
                valid = false;
                break;
            }
            ++found;
        }
    }
    FileSetFolder(previous, NULL);
    return valid && found == ordinary;
}

bool CompactionMirrors(ArchiveService* service, uint32_t metadataEnd, JournalSink sink,
                       void* context, uint32_t* count) {
    Folders folders = {0};
    for(unsigned app = 1; app < 32; ++app) {
        struct UsbFilesFolder folder;
        uint16_t n;
        if(UsbFilesFolder(app, &folder) || UsbFilesRawCount(app, &n) || n > 255) {
            return false;
        }
        if(n && (folder.table < 0x400 || (folder.table & 1) || folder.table > metadataEnd ||
                 (uint32_t)n * 72 > metadataEnd - folder.table)) {
            return false;
        }
        if(!FolderMatches(service, metadataEnd, app, folder.table, n)) {
            return false;
        }
        folders.table[app] = folder.table;
        folders.count[app] = n;
    }
    uint32_t previous = 0;
    if(!UsbFilesClipboard(&previous) || previous > metadataEnd - 72) {
        return false;
    }
    RecoveryMirror clipboard = {previous, FILE_ID_CLIPBOARD};
    *count = 1;
    if(sink && !ArchiveJournalWords(&clipboard, sizeof clipboard, sink, context)) {
        return false;
    }
    for(;;) {
        unsigned app = 0;
        uint32_t address = 0xffffffff;
        for(unsigned i = 1; i < 32; ++i) {
            if(folders.next[i] < folders.count[i]) {
                uint32_t candidate = folders.table[i] + (uint32_t)folders.next[i] * 72;
                if(candidate < address) {
                    address = candidate;
                    app = i;
                }
            }
        }
        if(!app) {
            break;
        }
        struct UsbFilesFile file;
        char password[7];
        if(UsbFilesRawFile(app, folders.next[app]++, &file, password) || !file.id) {
            return false;
        }
        if(file.id == FILE_ID_CLIPBOARD) {
            continue;
        }
        if(address <= previous) {
            return false;
        }
        previous = address;
        RecoveryMirror mirror = {address, file.id};
        ++*count;
        if(sink && !ArchiveJournalWords(&mirror, sizeof mirror, sink, context)) {
            return false;
        }
    }
    return true;
}

uint32_t CompactionSemantic(const ArchiveRecord* record) {
    ArchiveNative n = record->native;
    n.saved = n.length;
    n.capacity = 0;
    n.position = 0;
    n.flags &= ~2u;
    return ArchiveCRC(&n, sizeof n);
}

int32_t CompactionPrepare(Compaction* plan, ArchiveService* service, uint32_t action,
                          uint16_t owner, uint16_t file) {
    if(!plan || !service || action > RECOVERY_ACTION_ARCHIVE) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    *plan = (Compaction){0};
    plan->service = service;
    ArchiveJournalBase(service, &plan->image, &plan->extra);
    const RecoveryImage* old;
    int32_t status = ArchiveJournalCurrent(service, &old);
    if(status) {
        return status;
    }
    const RecoveryExtra* previous = ArchiveJournalExtra(old);
    if(old && (old->done || (previous && previous->action && old->handoff != RECOVERY_RETIRING))) {
        return ARCHIVE_JOURNAL_PENDING;
    }
    plan->oldTail = service->store.append;
    plan->dirtyEnd = plan->oldTail;
    if(plan->oldTail < service->store.limit && Read32(plan->oldTail) == 0xc0ffeead) {
        return ARCHIVE_STORE_CORRUPT;
    }
    uint32_t owned = 0;
    status = ArchiveJournalExtent(service, plan->oldTail, &owned);
    if(!status) {
        plan->dirtyEnd = owned;
    } else if(status != ARCHIVE_RECORD_OTHER) {
        return status;
    }
    ArchiveRecord pending;
    if(!ArchiveRecordPending(plan->oldTail, service->store.limit, &pending)) {
        if(owned && owned != plan->oldTail + pending.size) {
            return ARCHIVE_JOURNAL_INVALID;
        }
        plan->dirtyEnd = plan->oldTail + pending.size;
    }
    bool hole = false;
    for(unsigned i = 1; i < 32; ++i) {
        uint32_t a = Read32(service->firmware.directory + i * 4);
        if(!a) {
            hole = true;
            continue;
        }
        if(hole) {
            return COMPACTION_CHANGED;
        }
        if(a < service->firmware.applets.begin || a >= service->store.limit ||
           Read32(a) != 0xc0ffeead) {
            return ARCHIVE_STORE_CORRUPT;
        }
        RecoveryCatalog* catalogEntry = &plan->catalog[plan->image.catalogCount++];
        *catalogEntry = (RecoveryCatalog){a, Read16(a + 20), Read32(a + 8), Read32(a + 16)};
    }
    /* First pass computes packed positions and preserves logical directory order. */
    AppletWalkState walk;
    AppletWalkEntry entry;
    AppletWalkBegin(&service->store.layout, APPLET_WALK_TAIL, &walk);
    uint32_t next = service->store.layout.begin;
    while(AppletWalkNext(&service->store.layout, &walk, &entry)) {
        if(ShouldKeep(&entry, service->store.limit)) {
            BuildCatalog(plan, &entry, next);
            next += entry.size;
        }
    }
    if(walk.stop == APPLET_WALK_UNSAFE || walk.cursor != plan->oldTail ||
       next > service->store.limit) {
        return ARCHIVE_STORE_CORRUPT;
    }
    plan->newTail = next;
    if(plan->catalogMapped != ((1u << plan->image.catalogCount) - 1)) {
        return COMPACTION_CHANGED;
    }
    if(plan->newTail == plan->oldTail && plan->dirtyEnd == plan->oldTail) {
        return COMPACTION_NOTHING;
    }
    uint32_t clean = plan->dirtyEnd;
    while(clean < service->store.limit && UsbFilesMemoryByte(clean) == 255) {
        ++clean;
    }
    plan->freeBytes = clean - plan->newTail;
    if(clean < service->store.limit) {
        plan->freeBytes = plan->freeBytes > 4 ? plan->freeBytes - 4 : 0;
    }
    uint32_t cursor = service->store.layout.begin;
    while(cursor < plan->dirtyEnd) {
        if(plan->image.stepCount >= RECOVERY_MAX_STEPS) {
            return COMPACTION_LIMIT;
        }
        FlashSector sector;
        if(FlashEngineSector(&service->identity.device, cursor, &sector) ||
           sector.begin != cursor || sector.end > service->store.limit) {
            return COMPACTION_LIMIT;
        }
        plan->steps[plan->image.stepCount++] =
            (RecoveryStep){.target = cursor, .length = sector.end - cursor};
        cursor = sector.end;
    }
    if(!plan->image.stepCount || !GenerateParts(plan, true, NULL, NULL)) {
        return COMPACTION_LIMIT;
    }
    if(!plan->changed) {
        return COMPACTION_NOTHING;
    }
    plan->image.partOffset = plan->image.stepOffset + plan->image.stepCount * sizeof(RecoveryStep);
    plan->image.catalogOffset =
        plan->image.partOffset + plan->image.partCount * sizeof(RecoveryPart);
    plan->extra.mirrorOffset = plan->image.catalogOffset +
                               plan->image.catalogCount * sizeof(RecoveryCatalog) +
                               sizeof(RecoveryExtra);
    uint32_t mirrors;
    if(!CompactionMirrors(service, plan->extra.metadataEnd, NULL, NULL, &mirrors)) {
        return COMPACTION_CHANGED;
    }
    if(mirrors > 4096) {
        return COMPACTION_LIMIT;
    }
    plan->extra.mirrorCount = mirrors;
    plan->extra.bytes = sizeof(RecoveryExtra) + mirrors * sizeof(RecoveryMirror);
    plan->image.bytes = plan->extra.mirrorOffset + mirrors * sizeof(RecoveryMirror);
    plan->image.capsuleOffset = plan->image.bytes;
    if(plan->image.bytes > 0x10000 ||
       plan->image.bytes > service->workspace.unit - 0x88 - ARCHIVE_RECEIPT_AREA ||
       plan->image.capsuleLength >
           service->workspace.unit - 0x88 - ARCHIVE_RECEIPT_AREA - plan->image.bytes) {
        return COMPACTION_LIMIT;
    }
    if(action) {
        uint32_t app, descriptor, data;
        ArchiveRecord record = {0};
        ArchiveEncoding encoding;
        if(!_OS3K_AppletLookupById(owner, NULL, &app) || !app ||
           ArchiveFileEntry(app, file, &descriptor) ||
           !ArchiveNativeRead(descriptor, service->store.layout.ramBase,
                              service->store.layout.ramTop, &record, &data)) {
            return ARCHIVE_STORE_SOURCE;
        }
        /* Native restart snapshots current lengths and discards undo tails. */
        record.native.saved = record.native.length;
        record.extent = record.native.length;
        if(!ArchiveCodecPrepare(data, record.extent, &encoding)) {
            return ARCHIVE_STORE_SOURCE;
        }
        if(ArchiveRecordSize(encoding.stored, 1) > plan->freeBytes) {
            return ARCHIVE_STORE_FULL;
        }
        plan->extra.action = action;
        plan->extra.owner = owner;
        plan->extra.file = file;
        plan->extra.extent = record.extent;
        plan->extra.checksum = encoding.checksum;
        plan->extra.semantic = CompactionSemantic(&record);
        plan->extra.serial = service->store.nextSerial;
        plan->image.previousStartup = FILE_MANAGER_APPLET_ID;
    }
    return 0;
}

static bool EmitCompactionPlan(void* context, const RecoveryImage* image, JournalSink sink,
                               void* output) {
    Compaction* plan = context;
    uint32_t count;
    return ArchiveJournalWords(image, sizeof *image, sink, output) &&
           ArchiveJournalWords(plan->steps, image->stepCount * sizeof(RecoveryStep), sink,
                               output) &&
           GenerateParts(plan, false, sink, output) &&
           ArchiveJournalWords(plan->catalog, image->catalogCount * sizeof(RecoveryCatalog), sink,
                               output) &&
           ArchiveJournalWords(&plan->extra, sizeof plan->extra, sink, output) &&
           CompactionMirrors(plan->service, plan->extra.metadataEnd, sink, output, &count) &&
           count == plan->extra.mirrorCount;
}

int32_t CompactionPublish(Compaction* plan, ArchiveProgress progress, void* context) {
    if(!plan || !plan->changed) {
        return COMPACTION_NOTHING;
    }
    return ArchiveJournalPublish(plan->service, &plan->image, EmitCompactionPlan, plan, progress,
                                 context);
}

void CompactionStart(const ArchiveService* service) {
    uint32_t address = service->identity.device.ramEnd - 0x2800 + 16,
             top = service->identity.device.ramEnd - 16, jump = service->firmware.trampoline;
    __asm__ volatile("ori.w #0x0700,%%sr" ::: "cc", "memory");
    volatile uint16_t* code = (volatile uint16_t*)(uintptr_t)address;
    code[0] = 0x46fc;
    code[1] = 0x2700;
    code[2] = 0x2e7c;
    code[3] = top >> 16;
    code[4] = top;
    code[5] = 0x4ef9;
    code[6] = jump >> 16;
    code[7] = jump;
    __asm__ volatile("jmp (%0)" ::"a"(address) : "memory");
    __builtin_unreachable();
}

const RecoveryImage* CompactionPending(ArchiveService* service, const RecoveryExtra** extra) {
    const RecoveryImage* plan;
    if(extra) {
        *extra = NULL;
    }
    if(ArchiveJournalCurrent(service, &plan) || !plan || plan->done ||
       plan->handoff != RECOVERY_ACK) {
        return NULL;
    }
    const RecoveryExtra* extension = ArchiveJournalExtra(plan);
    if(!extension || (extension->action != RECOVERY_ACTION_BACKUP &&
                      extension->action != RECOVERY_ACTION_ARCHIVE)) {
        return NULL;
    }
    if(extra) {
        *extra = extension;
    }
    return plan;
}

int32_t CompactionFinish(ArchiveService* service, const RecoveryImage* plan) {
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    const RecoveryExtra* extension = ArchiveJournalExtra(plan);
    if(!extension || !extension->action || plan->done || plan->handoff != RECOVERY_ACK) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    volatile uint16_t* startup = (volatile uint16_t*)(uintptr_t)plan->ramStartup;
    if(*startup == FILE_MANAGER_APPLET_ID) {
        *startup = extension->originalStartup;
    }
    FlashDevice d = service->identity.device;
    d.ownedBegin = service->workspace.bank0;
    d.ownedEnd = service->workspace.scratch;
    uint32_t state = RECOVERY_RETIRING, completed = 0;
    int32_t status =
        FlashEngineProgram(&d, (uintptr_t)&plan->handoff, &state, 4, 16000000, &completed);
    return plan->handoff == RECOVERY_RETIRING ? 0 : status ? status : FLASH_ENGINE_VERIFY;
}

static bool FindPendingSource(ArchiveService* service, const RecoveryExtra* extension,
                              uint16_t* app, uint32_t* entry) {
    uint32_t index, data;
    ArchiveRecord record = {0};
    if(!_OS3K_AppletLookupById(extension->owner, NULL, &index) || !index ||
       ArchiveFileEntry(index, extension->file, entry) ||
       !ArchiveNativeRead(*entry, service->store.layout.ramBase, service->store.layout.ramTop,
                          &record, &data)) {
        return false;
    }
    if(record.native.length != extension->extent ||
       CompactionSemantic(&record) != extension->semantic ||
       ArchiveMemoryCRC(data, record.native.length) != extension->checksum) {
        return false;
    }
    *app = index;
    return true;
}

int32_t CompactionResume(ArchiveService* service, ArchiveProgress progress, void* context) {
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    const RecoveryExtra* extension;
    const RecoveryImage* image = CompactionPending(service, &extension);
    if(!image) {
        return 0;
    }
    uint16_t app;
    uint32_t entry;
    bool source = FindPendingSource(service, extension, &app, &entry), found = false;
    AppletWalkState walk;
    AppletWalkEntry item;
    AppletWalkBegin(&service->store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&service->store.layout, &walk, &item)) {
        if(item.id == ARCHIVE_FILE_KIND) {
            ArchiveRecord record;
            if(!ArchiveRecordRead(item.address, service->store.limit, &record) &&
               record.state == ARCHIVE_LIVE && record.serial == extension->serial &&
               record.owner == extension->owner && record.extent == extension->extent &&
               record.checksum == extension->checksum &&
               CompactionSemantic(&record) == extension->semantic && ArchiveRecordVerify(&record)) {
                found = true;
                break;
            }
        }
    }
    int32_t status = 0;
    if(!found && source) {
        uint32_t published;
        if(service->store.nextSerial > extension->serial) {
            status = ARCHIVE_STORE_SOURCE;
        } else {
            service->store.nextSerial = extension->serial;
            status = ArchiveStoreBackup(&service->store, extension->owner, entry, progress, context,
                                        &published);
            found = !status;
        }
    }
    if(found && source && extension->action == RECOVERY_ACTION_ARCHIVE) {
        int32_t previous = FileSetFolder(app, NULL);
        if(FileDelete(extension->file) < 0) {
            status = ARCHIVE_FILE_TARGET;
        }
        if(previous >= 0) {
            FileSetFolder(previous, NULL);
        }
    }
    int32_t finished = CompactionFinish(service, image);
    return status ? status : finished ? finished : found ? 0 : ARCHIVE_STORE_SOURCE;
}
