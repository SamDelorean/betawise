#include "ArchiveJournal.h"
#include "UsbFiles.h"
#include "RecoveryBlob.h"
#include "os3k.h"

static uint32_t Read32(uint32_t address) {
    uint32_t value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        value = value << 8 | UsbFilesMemoryByte(address + i);
    }
    return value;
}

static int32_t ProgramJournalBytes(const FlashDevice* device, uint32_t address, const void* bytes,
                                   uint32_t length) {
    uint32_t completed = 0;
    int32_t status = FlashEngineProgram(device, address, bytes, length, 16000000, &completed);
    /* A soft deadline cannot undo a completed durable write. */
    if(status == FLASH_ENGINE_LATE && completed == length) {
        status = 0;
    }
    return status ? status : completed == length ? 0 : FLASH_ENGINE_VERIFY;
}

static const RecoveryImage* ReadBank(const ArchiveService* service, uint32_t address) {
    const RecoveryImage* plan = (const RecoveryImage*)(uintptr_t)(address + 0x88);
    if(plan->commit != RECOVERY_COMMIT) {
        return NULL;
    }
    if(plan->bank0 != service->workspace.bank0 || plan->bank1 != service->workspace.bank1 ||
       plan->bankSize != service->workspace.unit || plan->base != service->identity.device.base ||
       plan->capacity != service->identity.device.capacity ||
       plan->ramEnd != service->identity.device.ramEnd ||
       plan->ownedBegin != service->firmware.applets.begin ||
       plan->ownedEnd != service->firmware.applets.end || RecoveryValidate(plan, (uintptr_t)plan) ||
       plan->capsuleOffset + plan->capsuleLength >
           service->workspace.unit - 0x88 - ARCHIVE_RECEIPT_AREA ||
       RecoveryCRC((const uint8_t*)plan + plan->capsuleOffset, plan->capsuleLength) !=
           plan->capsuleChecksum) {
        return (const RecoveryImage*)1;
    }
    return plan;
}

const RecoveryExtra* ArchiveJournalExtra(const RecoveryImage* plan) {
    return plan && plan->planVersion == 1
               ? (const RecoveryExtra*)((const uint8_t*)plan + plan->catalogOffset +
                                        plan->catalogCount * sizeof(RecoveryCatalog))
               : NULL;
}

int32_t ArchiveJournalCurrent(const ArchiveService* service, const RecoveryImage** image) {
    if(image) {
        *image = NULL;
    }
    if(!service || !image || service->workspace.unit < 0x10000) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    const RecoveryImage* firstBank = ReadBank(service, service->workspace.bank0);
    const RecoveryImage* secondBank = ReadBank(service, service->workspace.bank1);
    if((uintptr_t)firstBank == 1 && (uintptr_t)secondBank > 1 && !secondBank->done &&
       secondBank->handoff == RECOVERY_RETIRING) {
        firstBank = NULL;
    }
    if((uintptr_t)secondBank == 1 && (uintptr_t)firstBank > 1 && !firstBank->done &&
       firstBank->handoff == RECOVERY_RETIRING) {
        secondBank = NULL;
    }
    if((uintptr_t)firstBank == 1 || (uintptr_t)secondBank == 1) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    if(firstBank && secondBank &&
       (firstBank->generation - secondBank->generation == 0x80000000u ||
        (firstBank->generation == secondBank->generation &&
         (firstBank->checksum != secondBank->checksum || firstBank->done != secondBank->done ||
          firstBank->handoff != secondBank->handoff)))) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    *image =
        !firstBank || (secondBank && (int32_t)(secondBank->generation - firstBank->generation) > 0)
            ? secondBank
            : firstBank;
    return 0;
}

void ArchiveJournalBase(const ArchiveService* service, RecoveryImage* plan, RecoveryExtra* extra) {
    const FlashDevice* device = &service->identity.device;
    *plan = (RecoveryImage){0};
    *extra = (RecoveryExtra){0};
    plan->magic = RECOVERY_MAGIC;
    plan->commit = RECOVERY_COMMIT;
    plan->done = plan->handoff = 0xffffffff;
    plan->base = device->base;
    plan->capacity = device->capacity;
    plan->ownedBegin = service->firmware.applets.begin;
    plan->ownedEnd = service->firmware.applets.end;
    plan->ramEnd = device->ramEnd;
    plan->family = device->family;
    plan->width = device->width;
    plan->commandMask = device->commandMask;
    plan->unlock1 = device->unlock1;
    plan->unlock2 = device->unlock2;
    plan->regionCount = device->regionCount;
    for(unsigned i = 0; i < 4; ++i) {
        plan->regions[i] = device->regions[i];
    }
    plan->scratch = service->workspace.scratch;
    plan->scratchEnd = plan->scratch + service->workspace.unit;
    plan->bank0 = service->workspace.bank0;
    plan->bank1 = service->workspace.bank1;
    plan->bankSize = service->workspace.unit;
    plan->capsuleLength = sizeof RecoveryBlob;
    plan->capsuleChecksum = RECOVERY_BLOB_CRC;
    plan->managerId = 0xa1f1;
    plan->ramDirectory = service->firmware.directory;
    plan->ramInit = service->firmware.ramInit;
    plan->ramFullInit = service->firmware.ramFullInit;
    plan->ramProgress = service->firmware.ramProgress;
    plan->ramStartup = service->firmware.ramStartup;
    plan->previousStartup = *(const volatile uint16_t*)(uintptr_t)plan->ramStartup;
    plan->planVersion = 1;
    plan->stepOffset = sizeof *plan;
    extra->magic = RECOVERY_EXTRA_MAGIC;
    extra->metadataEnd = service->firmware.applets.ramBase;
    extra->originalStartup = plan->previousStartup;
}

bool ArchiveJournalWords(const void* words, uint32_t bytes, JournalSink sink, void* context) {
    if(bytes & 3) {
        return false;
    }
    const uint32_t* plan = words;
    while(bytes) {
        uint32_t value = *plan++;
        for(unsigned i = 0; i < 4; ++i) {
            if(!sink(context, value >> (24 - i * 8))) {
                return false;
            }
        }
        bytes -= 4;
    }
    return true;
}

typedef struct {
    const RecoveryImage* image;
    uint32_t offset, crc, address, total;
    FlashDevice device;
    uint8_t bytes[256] __attribute__((aligned(2)));
    uint16_t used;
    int32_t status;
    ArchiveProgress progress;
    void* context;
} Writer;

static bool CountPlanByte(void* context, uint8_t byte) {
    Writer* writer = context;
    uint32_t i = writer->offset++;
    bool skip = (i >= 16 && i < 32) || (i >= 208 && i < 212);
    if(i >= writer->image->stepOffset && i < writer->image->partOffset &&
       (i - writer->image->stepOffset) % 28 >= 20) {
        skip = true;
    }
    if(!skip) {
        writer->crc = ArchiveCRCByte(writer->crc, byte);
    }
    return writer->offset <= writer->image->bytes;
}

static bool FlushJournalBuffer(Writer* writer) {
    if(!writer->used) {
        return true;
    }
    writer->status =
        ProgramJournalBytes(&writer->device, writer->address + writer->offset - writer->used,
                            writer->bytes, writer->used);
    if(writer->status) {
        return false;
    }
    writer->used = 0;
    if(writer->progress) {
        writer->progress(writer->offset, writer->total, writer->context);
    }
    return true;
}

static bool WritePlanByte(void* context, uint8_t byte) {
    Writer* writer = context;
    if(writer->offset >= 20 && writer->offset < 24) {
        byte = 255; /* COMT is published last. */
    }
    writer->bytes[writer->used++] = byte;
    ++writer->offset;
    return writer->used < sizeof writer->bytes || FlushJournalBuffer(writer);
}

int32_t ArchiveJournalPublish(ArchiveService* service, RecoveryImage* plan, JournalEmit emit,
                              void* context, ArchiveProgress progress, void* progressContext) {
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    const RecoveryImage* old;
    int32_t status = ArchiveJournalCurrent(service, &old);
    if(status) {
        return status;
    }
    if(old && (old->done || (old->handoff != RECOVERY_ACK && old->handoff != RECOVERY_RETIRING))) {
        return ARCHIVE_JOURNAL_PENDING;
    }
    const RecoveryExtra* oldExtra = ArchiveJournalExtra(old);
    if(old && oldExtra && oldExtra->action && old->handoff != RECOVERY_RETIRING) {
        return ARCHIVE_JOURNAL_PENDING;
    }
    uint32_t bank = old && (uintptr_t)old == service->workspace.bank1 + 0x88
                        ? service->workspace.bank0
                        : service->workspace.bank1;
    plan->generation = old ? old->generation + 1 : 1;
    if(plan->capsuleOffset < plan->bytes ||
       plan->capsuleOffset > service->workspace.unit - 0x88 - ARCHIVE_RECEIPT_AREA ||
       plan->capsuleLength >
           service->workspace.unit - 0x88 - ARCHIVE_RECEIPT_AREA - plan->capsuleOffset) {
        return ARCHIVE_JOURNAL_FULL;
    }
    plan->checksum = RecoveryEnvelopeCRC(plan);
    plan->planChecksum = 0;
    Writer writer = {.image = plan, .crc = 0xffffffff};
    if(!emit(context, plan, CountPlanByte, &writer) || writer.offset != plan->bytes) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    plan->planChecksum = ~writer.crc;
    FlashDevice device = service->identity.device;
    device.ownedBegin = service->workspace.bank0;
    device.ownedEnd = service->workspace.scratch;
    if(old) {
        uint32_t retiring = RECOVERY_RETIRING;
        status = ProgramJournalBytes(&device, (uintptr_t)&old->handoff, &retiring, 4);
        if(status) {
            return status;
        }
    }
    status = FlashEngineErase(&device, bank, 16000000);
    if(status && status != FLASH_ENGINE_LATE) {
        return status;
    }
    writer = (Writer){.image = plan,
                      .address = bank + 0x88,
                      .device = device,
                      .total = plan->capsuleOffset + plan->capsuleLength,
                      .progress = progress,
                      .context = progressContext};
    if(!emit(context, plan, WritePlanByte, &writer) || writer.offset != plan->bytes ||
       !FlushJournalBuffer(&writer)) {
        return writer.status ? writer.status : ARCHIVE_JOURNAL_INVALID;
    }
    while(writer.offset < plan->capsuleOffset) {
        if(!WritePlanByte(&writer, 255)) {
            return writer.status;
        }
    }
    for(unsigned i = 0; i < sizeof RecoveryBlob; ++i) {
        if(!WritePlanByte(&writer, RecoveryBlob[i])) {
            return writer.status;
        }
    }
    if(!FlushJournalBuffer(&writer)) {
        return writer.status;
    }
    const RecoveryImage* staged = (const RecoveryImage*)(uintptr_t)(bank + 0x88);
    if(RecoveryValidateStaged(staged, (uintptr_t)staged) ||
       RecoveryCRC((const uint8_t*)staged + plan->capsuleOffset, plan->capsuleLength) !=
           plan->capsuleChecksum) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    uint32_t commit = RECOVERY_COMMIT;
    status = ProgramJournalBytes(&device, (uintptr_t)&staged->commit, &commit, 4);
    if(staged->commit != RECOVERY_COMMIT) {
        return status ? status : FLASH_ENGINE_VERIFY;
    }
    if(RecoveryValidate(staged, (uintptr_t)staged)) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    return 0;
}

typedef struct {
    RecoveryExtra extra;
    RecoveryStep step;
    RecoveryPart part;
    RecoveryCatalog catalog[31];
} Checkpoint;

static bool EmitCheckpoint(void* context, const RecoveryImage* plan, JournalSink sink,
                           void* output) {
    Checkpoint* checkpoint = context;
    return ArchiveJournalWords(plan, sizeof *plan, sink, output) &&
           ArchiveJournalWords(&checkpoint->step, sizeof checkpoint->step, sink, output) &&
           ArchiveJournalWords(&checkpoint->part, sizeof checkpoint->part, sink, output) &&
           ArchiveJournalWords(checkpoint->catalog, plan->catalogCount * sizeof(RecoveryCatalog),
                               sink, output) &&
           ArchiveJournalWords(&checkpoint->extra, sizeof checkpoint->extra, sink, output);
}

static int32_t RotateJournal(ArchiveService* service, ArchiveProgress progress, void* context) {
    RecoveryImage plan;
    Checkpoint checkpoint = {0};
    ArchiveJournalBase(service, &plan, &checkpoint.extra);
    for(unsigned i = 1; i < 32; ++i) {
        uint32_t address = Read32(service->firmware.directory + i * 4);
        if(!address) {
            continue;
        }
        RecoveryCatalog* entry = &checkpoint.catalog[plan.catalogCount++];
        entry->address = address;
        entry->id = Read32(address + 20) >> 16;
        entry->ram = Read32(address + 8);
        entry->flags = Read32(address + 16);
    }
    FlashSector sector;
    if(FlashEngineSector(&service->identity.device, service->workspace.bank0 - 1, &sector) ||
       sector.begin < service->firmware.applets.begin) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    plan.stepCount = plan.partCount = 1;
    plan.partOffset = plan.stepOffset + sizeof(RecoveryStep);
    plan.catalogOffset = plan.partOffset + sizeof(RecoveryPart);
    plan.bytes =
        plan.catalogOffset + plan.catalogCount * sizeof(RecoveryCatalog) + sizeof(RecoveryExtra);
    plan.capsuleOffset = plan.bytes;
    plan.done = 0;
    plan.handoff = RECOVERY_ACK;
    checkpoint.extra.bytes = sizeof checkpoint.extra;
    checkpoint.extra.mirrorOffset = plan.bytes;
    checkpoint.step = (RecoveryStep){sector.begin,
                                     sector.end - sector.begin,
                                     ArchiveMemoryCRC(sector.begin, sector.end - sector.begin),
                                     0,
                                     1,
                                     0,
                                     0};
    checkpoint.part = (RecoveryPart){sector.begin, 0, sector.end - sector.begin};
    return ArchiveJournalPublish(service, &plan, EmitCheckpoint, &checkpoint, progress, context);
}

static int32_t FindReceiptLog(const ArchiveService* service, uint32_t* base, uint32_t* generation) {
    const RecoveryImage* plan;
    int32_t status = ArchiveJournalCurrent(service, &plan);
    if(status) {
        return status;
    }
    if(plan && plan->done) {
        return ARCHIVE_JOURNAL_PENDING;
    }
    *base = (plan ? (uint32_t)(uintptr_t)plan - 0x88 : service->workspace.bank0) +
            service->workspace.unit - ARCHIVE_RECEIPT_AREA;
    *generation = plan ? plan->generation : 0;
    return 0;
}

int32_t ArchiveJournalIntentKind(ArchiveService* service, uint32_t address, uint32_t bytes,
                                 uint32_t headerCRC, uint32_t checksum, uint16_t kind,
                                 uint16_t owner, ArchiveProgress progress, void* context) {
    uint32_t base, generation;
    if(kind != ARCHIVE_FILE_KIND && kind != ARCHIVE_APPLET_KIND) {
        return ARCHIVE_JOURNAL_INVALID;
    }
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    for(unsigned attempt = 0; attempt < 2; ++attempt) {
        int32_t status = FindReceiptLog(service, &base, &generation);
        if(status) {
            return status;
        }
        for(unsigned offset = 0; offset < ARCHIVE_RECEIPT_AREA; offset += 32) {
            uint32_t slot = base + offset;
            bool blank = true;
            for(unsigned i = 0; i < 32; ++i) {
                if(UsbFilesMemoryByte(slot + i) != 255) {
                    blank = false;
                    break;
                }
            }
            if(!blank) {
                continue;
            }
            ArchiveReceipt r = {generation, address,  bytes,
                                headerCRC,  checksum, (uint32_t)kind << 16 | owner};
            uint8_t wire[32] __attribute__((aligned(2)));
            ArchiveReceiptBuild(wire, &r);
            FlashDevice device = service->identity.device;
            device.ownedBegin = service->workspace.bank0;
            device.ownedEnd = service->workspace.scratch;
            status = ProgramJournalBytes(&device, slot + 4, wire + 4, 28);
            if(status) {
                return status;
            }
            status = ProgramJournalBytes(&device, slot, wire, 4);
            ArchiveReceipt check;
            if(!ArchiveReceiptRead(slot, generation, service->firmware.applets.begin,
                                   service->workspace.bank0, &check)) {
                return status ? status : FLASH_ENGINE_VERIFY;
            }
            return 0;
        }
        status = RotateJournal(service, progress, context);
        if(status) {
            return status;
        }
    }
    return ARCHIVE_JOURNAL_FULL;
}

int32_t ArchiveJournalExtent(const ArchiveService* service, uint32_t address, uint32_t* end) {
    uint32_t base, generation;
    int32_t status = FindReceiptLog(service, &base, &generation);
    if(status) {
        return status;
    }
    bool found = false;
    ArchiveReceipt r;
    for(unsigned offset = 0; offset < ARCHIVE_RECEIPT_AREA; offset += 32) {
        if(ArchiveReceiptRead(base + offset, generation, service->firmware.applets.begin,
                              service->workspace.bank0, &r) &&
           r.address == address) {
            *end = r.address + r.bytes;
            found = true;
        }
    }
    return found ? 0 : ARCHIVE_RECORD_OTHER;
}

int32_t ArchiveJournalIntent(void* service, uint32_t address, uint32_t bytes, uint32_t headerCRC,
                             uint32_t checksum, uint16_t owner, ArchiveProgress progress,
                             void* context) {
    return ArchiveJournalIntentKind(service, address, bytes, headerCRC, checksum, ARCHIVE_FILE_KIND,
                                    owner, progress, context);
}
