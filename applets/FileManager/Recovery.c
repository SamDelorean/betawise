#include "Recovery.h"
#include "RecoveryDisplay.h"
#include <stddef.h>
extern int32_t FlashWorker(FlashCommand* command);
#define AT(a) ((const volatile uint8_t*)(uintptr_t)(a))

static uint32_t UpdateCrc(uint32_t crc, uint8_t byte) {
    static const uint32_t nibble[16]
#ifndef RECOVERY_VALIDATION_ONLY
        __attribute__((section(".recovery.crc.table")))
#endif
        = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
           0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
           0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    crc ^= byte;
    crc = (crc >> 4) ^ nibble[crc & 15];
    return (crc >> 4) ^ nibble[crc & 15];
}

uint32_t RecoveryCRC(const volatile void* bytes, uint32_t length) {
    const volatile uint8_t* cursor = bytes;
    uint32_t crc = 0xffffffffu;
    while(length--) {
        crc = UpdateCrc(crc, *cursor++);
    }
    return ~crc;
}

static const RecoveryStep* GetStep(const RecoveryImage* plan, unsigned i) {
    return (const RecoveryStep*)((const uint8_t*)plan + plan->stepOffset) + i;
}

static const RecoveryPart* GetPart(const RecoveryImage* plan, unsigned i) {
    return (const RecoveryPart*)((const uint8_t*)plan + plan->partOffset) + i;
}

static const RecoveryExtra* GetRecoveryExtra(const RecoveryImage* plan) {
    return plan->planVersion == 1
               ? (const RecoveryExtra*)((const uint8_t*)plan + plan->catalogOffset +
                                        plan->catalogCount * sizeof(RecoveryCatalog))
               : 0;
}

uint32_t RecoveryImageCRC(const RecoveryImage* plan) {
    uint32_t crc = 0xffffffffu;
    for(uint32_t i = 0; i < plan->bytes; ++i) {
        int skip =
            i >= offsetof(RecoveryImage, checksum) && i < offsetof(RecoveryImage, handoff) + 4;
        if(i >= offsetof(RecoveryImage, planChecksum) &&
           i < offsetof(RecoveryImage, planChecksum) + 4) {
            skip = 1;
        }
        if(i >= plan->stepOffset && i < plan->partOffset) {
            uint32_t offset = i - plan->stepOffset;
            /* Avoid division helpers on the 68000. */
            while(offset >= sizeof(RecoveryStep)) {
                offset -= sizeof(RecoveryStep);
            }
            if(offset >= offsetof(RecoveryStep, prepared)) {
                skip = 1;
            }
        }
        if(!skip) {
            crc = UpdateCrc(crc, ((const volatile uint8_t*)plan)[i]);
        }
    }
    return ~crc;
}

uint32_t RecoveryEnvelopeCRC(const RecoveryImage* plan) {
    uint32_t crc = 0xffffffffu;
    for(unsigned i = 0; i < RECOVERY_BOOT_PREFIX_BYTES; ++i) {
        if(i >= 16 && i < 32) {
            continue;
        }
        crc = UpdateCrc(crc, ((const volatile uint8_t*)plan)[i]);
    }
    return ~crc;
}

static int ContainsRange(uint32_t begin, uint32_t end, uint32_t a, uint32_t n) {
    return a >= begin && a <= end && n <= end - a;
}

static int RangesOverlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m) {
    return a < b + m && b < a + n;
}

static void LoadFlashDevice(const RecoveryImage* plan, FlashDevice* device) {
    device->base = plan->base;
    device->capacity = plan->capacity;
    device->ownedBegin = plan->ownedBegin;
    device->ownedEnd = plan->ownedEnd;
    device->ramEnd = plan->ramEnd;
    device->family = plan->family;
    device->width = plan->width;
    device->commandMask = plan->commandMask;
    device->unlock1 = plan->unlock1;
    device->unlock2 = plan->unlock2;
    device->regionCount = plan->regionCount;
    device->reserved = 0;
    for(unsigned i = 0; i < 4; ++i) {
        device->regions[i].offset = plan->regions[i].offset;
        device->regions[i].count = plan->regions[i].count;
        device->regions[i].size = plan->regions[i].size;
    }
}

static int IsWholeSector(const FlashDevice* device, uint32_t begin, uint32_t length) {
    FlashSector sector;
    return ContainsRange(device->ownedBegin, device->ownedEnd, begin, length) &&
           !FlashEngineSector(device, begin, &sector) && sector.begin == begin &&
           sector.end - sector.begin == length;
}

static int32_t ValidatePlan(const RecoveryImage* plan, uint32_t address, bool staged) {
    if(!plan || (uintptr_t)plan != address || (address & 1) || plan->magic != RECOVERY_MAGIC ||
       plan->version || plan->planVersion > 1 ||
       plan->commit != (staged ? 0xffffffffu : RECOVERY_COMMIT) || plan->bytes < sizeof *plan ||
       plan->bytes > 0x10000 || plan->regionCount > 4 || plan->family > 255 || plan->width > 255 ||
       plan->commandMask > 65535 || plan->managerId > 65535 || plan->previousStartup > 65535 ||
       (plan->handoff != 0xffffffffu && plan->handoff != RECOVERY_ACK &&
        plan->handoff != RECOVERY_RETIRING)) {
        return RECOVERY_INVALID;
    }
    FlashDevice device;
    LoadFlashDevice(plan, &device);
    if(FlashEngineValidate(&device) || !IsWholeSector(&device, plan->bank0, plan->bankSize) ||
       !IsWholeSector(&device, plan->bank1, plan->bankSize) || plan->bank0 == plan->bank1 ||
       plan->scratch >= plan->scratchEnd ||
       !IsWholeSector(&device, plan->scratch, plan->scratchEnd - plan->scratch) ||
       RangesOverlap(plan->scratch, plan->scratchEnd - plan->scratch, plan->bank0,
                     plan->bankSize) ||
       RangesOverlap(plan->scratch, plan->scratchEnd - plan->scratch, plan->bank1,
                     plan->bankSize)) {
        return RECOVERY_INVALID;
    }
    /* A native envelope prefix is reserved ahead of either journal image. */
    if((address != plan->bank0 + 0x88 && address != plan->bank1 + 0x88) ||
       plan->bankSize < 0x1000 || plan->bytes > plan->bankSize - 0x8c || !plan->stepCount ||
       plan->stepCount > RECOVERY_MAX_STEPS || plan->partCount > RECOVERY_MAX_PARTS ||
       plan->stepOffset != sizeof *plan ||
       plan->partOffset != plan->stepOffset + plan->stepCount * sizeof(RecoveryStep) ||
       plan->partOffset > plan->bytes ||
       plan->partCount * sizeof(RecoveryPart) > plan->bytes - plan->partOffset ||
       plan->capsuleOffset < plan->bytes || !plan->capsuleLength || plan->capsuleLength > 16384 ||
       (plan->capsuleOffset & 1) || (plan->capsuleLength & 1) ||
       plan->capsuleOffset > plan->bankSize - 0x8c ||
       plan->capsuleLength > plan->bankSize - 0x8c - plan->capsuleOffset ||
       RecoveryEnvelopeCRC(plan) != plan->checksum ||
       RecoveryImageCRC(plan) != plan->planChecksum) {
        return RECOVERY_INVALID;
    }
    if(plan->catalogCount > 31 ||
       plan->catalogOffset < plan->partOffset + plan->partCount * sizeof(RecoveryPart) ||
       plan->catalogOffset > plan->bytes ||
       plan->catalogCount * sizeof(RecoveryCatalog) > plan->bytes - plan->catalogOffset ||
       !ContainsRange(0x400, 0x8000, plan->ramDirectory, 128) || (plan->ramDirectory & 1) ||
       !ContainsRange(0x400, 0x8000, plan->ramInit, 2) || (plan->ramInit & 1) ||
       plan->ramFullInit != plan->ramInit - 2 ||
       !ContainsRange(0x400, 0x8000, plan->ramFullInit, 2) ||
       !ContainsRange(0x400, 0x8000, plan->ramProgress, 1) ||
       !ContainsRange(0x408, 0x8000, plan->ramStartup, 2) || (plan->ramStartup & 1)) {
        return RECOVERY_INVALID;
    }
    const RecoveryCatalog* catalog =
        (const RecoveryCatalog*)((const uint8_t*)plan + plan->catalogOffset);
    for(unsigned i = 0; i < plan->catalogCount; ++i) {
        if((catalog[i].address & 1) ||
           !ContainsRange(plan->ownedBegin, plan->ownedEnd, catalog[i].address, 0x8c) ||
           !catalog[i].id || catalog[i].id > 65535 || catalog[i].ram > plan->ramEnd ||
           (catalog[i].flags & 0xff000000u) != 0xff000000u) {
            return RECOVERY_INVALID;
        }
        /* Preserve logical directory order, which need not be physical order.
         * Retained native file folders are indexed by this directory. */
        for(unsigned j = 0; j < i; ++j) {
            if(catalog[i].id == catalog[j].id || catalog[i].address == catalog[j].address) {
                return RECOVERY_INVALID;
            }
        }
    }
    if(plan->planVersion == 1) {
        uint32_t offset = plan->catalogOffset + plan->catalogCount * sizeof(RecoveryCatalog);
        const RecoveryExtra* extra = GetRecoveryExtra(plan);
        if(!ContainsRange(0, plan->bytes, offset, sizeof *extra) ||
           extra->magic != RECOVERY_EXTRA_MAGIC || extra->bytes < sizeof *extra ||
           extra->bytes > plan->bytes - offset || extra->mirrorCount > 4096 ||
           (extra->mirrorOffset & 1) || extra->mirrorOffset < offset + sizeof *extra ||
           extra->mirrorOffset > offset + extra->bytes ||
           extra->mirrorCount * sizeof(RecoveryMirror) >
               offset + extra->bytes - extra->mirrorOffset ||
           extra->metadataEnd < 0x400 || extra->metadataEnd > plan->ramEnd - 0x2800 ||
           extra->originalStartup > 65535 || extra->action > RECOVERY_ACTION_INSTALL ||
           (extra->action &&
            (!extra->owner || extra->owner > 65535 || plan->previousStartup != plan->managerId)) ||
           (extra->action && extra->action != RECOVERY_ACTION_INSTALL &&
            (!extra->file || extra->file > 65535 || extra->file == 0xcb || !extra->serial ||
             extra->extent > 0x80000))) {
            return RECOVERY_INVALID;
        }
        if(extra->action == RECOVERY_ACTION_INSTALL &&
           ((extra->file & 1) || !ContainsRange(0x400, extra->metadataEnd, extra->file, 320) ||
            (extra->serial & 1) ||
            !ContainsRange(plan->ownedBegin, plan->ownedEnd, extra->serial, extra->extent) ||
            extra->extent < 154 || (extra->semantic & 1) || extra->semantic < extra->metadataEnd ||
            extra->semantic > plan->ramEnd - 0x2800)) {
            return RECOVERY_INVALID;
        }
        const RecoveryMirror* mirrors =
            (const RecoveryMirror*)((const uint8_t*)plan + extra->mirrorOffset);
        for(unsigned i = 0; i < extra->mirrorCount; ++i) {
            if((mirrors[i].address & 1) ||
               !ContainsRange(0x400, extra->metadataEnd, mirrors[i].address, 72) ||
               !mirrors[i].id || mirrors[i].id > 65535 ||
               (i && mirrors[i].address <= mirrors[i - 1].address)) {
                return RECOVERY_INVALID;
            }
        }
    }
    for(unsigned i = 0; i < plan->stepCount; ++i) {
        const RecoveryStep* step = GetStep(plan, i);
        if(!IsWholeSector(&device, step->target, step->length) ||
           step->length > plan->scratchEnd - plan->scratch ||
           RangesOverlap(step->target, step->length, plan->bank0, plan->bankSize) ||
           RangesOverlap(step->target, step->length, plan->bank1, plan->bankSize) ||
           RangesOverlap(step->target, step->length, plan->scratch,
                         plan->scratchEnd - plan->scratch) ||
           step->first > plan->partCount || step->count > plan->partCount - step->first) {
            return RECOVERY_INVALID;
        }
        uint32_t end = 0;
        for(unsigned j = 0; j < step->count; ++j) {
            const RecoveryPart* part = GetPart(plan, step->first + j);
            if(!part->length || part->offset < end || part->offset > step->length ||
               part->length > step->length - part->offset ||
               !ContainsRange(plan->base, plan->base + plan->capacity, part->source,
                              part->length) ||
               RangesOverlap(part->source, part->length, plan->scratch,
                             plan->scratchEnd - plan->scratch)) {
                return RECOVERY_INVALID;
            }
            end = part->offset + part->length;
            if((RangesOverlap(part->source, part->length, plan->bank0, plan->bankSize) ||
                RangesOverlap(part->source, part->length, plan->bank1, plan->bankSize)) &&
               !ContainsRange(address + plan->partOffset + plan->partCount * sizeof(RecoveryPart),
                              address + plan->bytes, part->source, part->length)) {
                return RECOVERY_INVALID;
            }
            /* A future source cannot have been destroyed by an earlier step. */
            for(unsigned k = 0; k < i; ++k) {
                if(RangesOverlap(part->source, part->length, GetStep(plan, k)->target,
                                 GetStep(plan, k)->length)) {
                    return RECOVERY_DEPENDENCY;
                }
            }
        }
        for(unsigned k = 0; k < i; ++k) {
            if(RangesOverlap(step->target, step->length, GetStep(plan, k)->target,
                             GetStep(plan, k)->length)) {
                return RECOVERY_DEPENDENCY;
            }
        }
    }
    return 0;
}

int32_t RecoveryValidate(const RecoveryImage* plan, uint32_t address) {
    return ValidatePlan(plan, address, false);
}

int32_t RecoveryValidateStaged(const RecoveryImage* plan, uint32_t address) {
    return ValidatePlan(plan, address, true);
}
#ifndef RECOVERY_VALIDATION_ONLY
static int32_t RunFlashCommand(const RecoveryImage* plan, unsigned operationCode, uint32_t address,
                               const void* source, uint32_t length) {
    FlashCommand command;
    command.operation = operationCode;
    command.base = plan->base;
    command.address = address;
    command.source = (uintptr_t)source;
    command.length = length;
    command.polls = 16000000;
    command.family = plan->family;
    command.width = plan->width;
    command.commandMask = plan->commandMask;
    command.unlock1 = plan->unlock1;
    command.unlock2 = plan->unlock2;
    int32_t result = FlashWorker(&command);
    return result == FLASH_ENGINE_LATE ? 0 : result;
}

static int32_t ClearProgressWord(const RecoveryImage* plan, const void* destination) {
    uint32_t zero = 0;
    return RunFlashCommand(plan, FLASH_ENGINE_PROGRAM, (uintptr_t)destination, &zero, 4);
}

static int32_t WriteHandoff(const RecoveryImage* plan, uint32_t value) {
    return RunFlashCommand(plan, FLASH_ENGINE_PROGRAM, (uintptr_t)&plan->handoff, &value, 4);
}

static int32_t CopyFlashRange(const RecoveryImage* plan, uint32_t destination, uint32_t source,
                              uint32_t length) {
    uint8_t buffer[256];
    while(length) {
        unsigned n = length > sizeof buffer ? sizeof buffer : length;
        for(unsigned i = 0; i < n; ++i) {
            buffer[i] = AT(source)[i];
        }
        int32_t result = RunFlashCommand(plan, FLASH_ENGINE_PROGRAM, destination, buffer, n);
        if(result) {
            return result;
        }
        destination += n;
        source += n;
        length -= n;
    }
    return 0;
}

__attribute__((section(".entry"))) int32_t RecoveryExecute(const RecoveryImage* plan,
                                                           uint32_t address, uint32_t operation) {
    int32_t result = RecoveryValidate(plan, address);
    if(result) {
        return result;
    }
    /* Stack validation happens before the first erase. */
    uint32_t stack;
    if(!ContainsRange(0x400, plan->ramEnd, (uintptr_t)&stack, 4)) {
        return RECOVERY_INVALID;
    }
    if(operation == RECOVERY_RETIRE) {
        if(plan->done != 0 || plan->handoff == 0xffffffffu) {
            return RECOVERY_INVALID;
        }
        return plan->handoff == RECOVERY_RETIRING ? 0 : WriteHandoff(plan, RECOVERY_RETIRING);
    }
    if(operation == RECOVERY_HANDOFF) {
        if(plan->done != 0) {
            return RECOVERY_INVALID;
        }
        if(plan->handoff != 0xffffffffu) {
            return 0;
        }
        const RecoveryCatalog* catalog =
            (const RecoveryCatalog*)((const uint8_t*)plan + plan->catalogOffset);
        for(unsigned i = 0; i < plan->catalogCount; ++i) {
            uint32_t headerAddress = catalog[i].address;
            if(*(const volatile uint32_t*)(uintptr_t)headerAddress != 0xc0ffeeadu ||
               *(const volatile uint16_t*)(uintptr_t)(headerAddress + 0x14) != catalog[i].id ||
               *(const volatile uint32_t*)(uintptr_t)(headerAddress + 8) != catalog[i].ram ||
               *(const volatile uint32_t*)(uintptr_t)(headerAddress + 0x10) != catalog[i].flags) {
                return RECOVERY_INVALID;
            }
        }
        if(*(volatile uint16_t*)(uintptr_t)plan->ramFullInit == 0x0d89) {
            const RecoveryExtra* extra = GetRecoveryExtra(plan);
            if(extra) {
                const RecoveryMirror* mirrors =
                    (const RecoveryMirror*)((const uint8_t*)plan + extra->mirrorOffset);
                for(unsigned i = 0; i < extra->mirrorCount; ++i) {
                    if(*(volatile uint16_t*)(uintptr_t)(mirrors[i].address + 68) != mirrors[i].id) {
                        return RECOVERY_SOURCE;
                    }
                }
                for(unsigned i = 0; i < extra->mirrorCount; ++i) {
                    volatile uint32_t* fields =
                        (volatile uint32_t*)(uintptr_t)(mirrors[i].address + 36);
                    for(unsigned j = 0; j < 4; ++j) {
                        fields[j] = 0;
                    }
                }
            }
            if(extra && extra->action == RECOVERY_ACTION_INSTALL) {
                volatile uint16_t* ids = (volatile uint16_t*)(uintptr_t)extra->file;
                volatile uint32_t* flags = (volatile uint32_t*)(uintptr_t)(extra->file + 64);
                volatile uint32_t* usage = (volatile uint32_t*)(uintptr_t)(extra->file + 192);
                *(volatile uint32_t*)(uintptr_t)(plan->ramStartup - 8) = extra->semantic;
                for(unsigned i = 0; i < plan->catalogCount; ++i) {
                    if(catalog[i].id == extra->owner) {
                        ids[i + 1] = extra->owner;
                        flags[i + 1] = catalog[i].flags;
                        usage[i + 1] = 0; /* SDK-style INSTALL admits no ROM file allocation. */
                    }
                }
            }
            volatile uint32_t* directory = (volatile uint32_t*)(uintptr_t)plan->ramDirectory;
            for(unsigned i = 1; i < 32; ++i) {
                directory[i] = i <= plan->catalogCount ? catalog[i - 1].address : 0;
            }
            *(volatile uint16_t*)(uintptr_t)plan->ramInit = 0;
            *(volatile uint8_t*)(uintptr_t)plan->ramProgress = 0;
            *(volatile uint16_t*)(uintptr_t)plan->ramStartup = plan->previousStartup;
        }
        /* ROM work is now complete. A follow-up backup may change sectors,
         * so subsequent boots must not replay or reverify the finished plan. */
        return WriteHandoff(plan, RECOVERY_ACK);
    }
    if(operation != RECOVERY_RESUME) {
        return RECOVERY_INVALID;
    }
    RecoveryDisplay(plan->ramEnd, 0, plan->stepCount, true);
    for(unsigned i = 0; i < plan->stepCount; ++i) {
        const RecoveryStep* step = GetStep(plan, i);
        if(step->applied == 0) {
            if(RecoveryCRC(AT(step->target), step->length) != step->checksum) {
                return RECOVERY_SOURCE;
            }
            RecoveryDisplay(plan->ramEnd, i + 1, plan->stepCount, false);
            continue;
        }
        if(plan->done == 0) {
            return RECOVERY_INVALID;
        }
        if(step->prepared != 0) {
            result = RunFlashCommand(plan, FLASH_ENGINE_ERASE, plan->scratch, 0,
                                     plan->scratchEnd - plan->scratch);
            if(result) {
                return result;
            }
            for(unsigned j = 0; j < step->count; ++j) {
                const RecoveryPart* part = GetPart(plan, step->first + j);
                result =
                    CopyFlashRange(plan, plan->scratch + part->offset, part->source, part->length);
                if(result) {
                    return result;
                }
            }
            if(RecoveryCRC(AT(plan->scratch), step->length) != step->checksum) {
                return RECOVERY_SOURCE;
            }
            result = ClearProgressWord(plan, &step->prepared);
            if(result) {
                return result;
            }
        }
        if(RecoveryCRC(AT(step->target), step->length) != step->checksum) {
            if(RecoveryCRC(AT(plan->scratch), step->length) != step->checksum) {
                return RECOVERY_SOURCE;
            }
            result = RunFlashCommand(plan, FLASH_ENGINE_ERASE, step->target, 0, step->length);
            if(result) {
                return result;
            }
            result = CopyFlashRange(plan, step->target, plan->scratch, step->length);
            if(result) {
                return result;
            }
            if(RecoveryCRC(AT(step->target), step->length) != step->checksum) {
                return RECOVERY_SOURCE;
            }
        }
        result = ClearProgressWord(plan, &step->applied);
        if(result) {
            return result;
        }
        RecoveryDisplay(plan->ramEnd, i + 1, plan->stepCount, false);
    }
    return plan->done == 0 ? 0 : ClearProgressWord(plan, &plan->done);
}
#endif
