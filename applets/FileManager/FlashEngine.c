#include "Platform.h"
#include "FlashEngine.h"
#include <stddef.h>
#ifndef FLASH_ENGINE_HOST
#include "FlashBlob.h"
#endif

static int IsRangeWithin(uint32_t begin, uint32_t end, uint32_t address, uint32_t size) {
    return address >= begin && address <= end && size <= end - address;
}

int32_t FlashEngineValidate(const FlashDevice* device) {
    if(!device || device->base < 0x400000 || device->base > 0x7fffff || !device->capacity ||
       device->capacity > 0x800000 - device->base ||
       (device->width != 1 && device->width != 2) ||
       (FM_BUS_WIDTH && device->width != FM_BUS_WIDTH) ||
       (device->family != FLASH_ENGINE_INTEL && device->family != FLASH_ENGINE_AMD) ||
       (device->commandMask != 0xff && device->commandMask != 0xffff) ||
       (device->width == 1 && device->commandMask != 0xff) ||
       (device->width == 2 && ((device->base | device->ownedBegin | device->ownedEnd) & 1)) ||
       device->ramEnd < 0x4000 || device->ramEnd > 0x80000 ||
       device->ownedBegin > device->ownedEnd ||
       !IsRangeWithin(device->base, device->base + device->capacity, device->ownedBegin,
                      device->ownedEnd - device->ownedBegin) ||
       !device->regionCount || device->regionCount > 4) {
        return FLASH_ENGINE_RANGE;
    }
    if(device->family == FLASH_ENGINE_AMD &&
       (device->unlock1 >= device->capacity || device->unlock2 >= device->capacity ||
        (device->width == 2 && ((device->unlock1 | device->unlock2) & 1)))) {
        return FLASH_ENGINE_RANGE;
    }
    uint32_t cursor = 0;
    for(unsigned i = 0; i < device->regionCount; ++i) {
        const FlashRegion* region = &device->regions[i];
        if(region->offset != cursor || !region->count || region->count > 1024 || !region->size ||
           (region->size & 1)) {
            return FLASH_ENGINE_RANGE;
        }
        for(uint32_t n = 0; n < region->count; ++n) {
            if(region->size > device->capacity - cursor) {
                return FLASH_ENGINE_RANGE;
            }
            cursor += region->size;
        }
    }
    return cursor == device->capacity ? 0 : FLASH_ENGINE_RANGE;
}

int32_t FlashEngineSector(const FlashDevice* device, uint32_t address, FlashSector* sector) {
    if(FlashEngineValidate(device) || !sector || address < device->base ||
       address >= device->base + device->capacity) {
        return FLASH_ENGINE_RANGE;
    }
    uint32_t cursor = device->base;
    for(unsigned i = 0; i < device->regionCount; ++i) {
        const FlashRegion* region = &device->regions[i];
        for(uint32_t n = 0; n < region->count; ++n) {
            if(address >= cursor && address - cursor < region->size) {
                sector->begin = cursor;
                sector->end = cursor + region->size;
                return 0;
            }
            cursor += region->size;
        }
    }
    return FLASH_ENGINE_RANGE;
}
#ifdef FLASH_ENGINE_HOST
extern int32_t FlashEngineHostRun(FlashCommand* command);
#endif
#ifndef FLASH_ENGINE_HOST
static __attribute__((noinline)) int32_t RunCopied(const FlashDevice* device,
                                                   FlashCommand* command) {
    volatile uint16_t worker[(sizeof FlashBlob + 1) / 2];
    if(!IsRangeWithin(device->ramEnd - 0x2800 + 512, device->ramEnd, (uintptr_t)worker,
                      sizeof worker) ||
       !IsRangeWithin(0x400, device->ramEnd, (uintptr_t)command, sizeof *command)) {
        return FLASH_ENGINE_RANGE;
    }
    uint32_t sourceLength =
        command->operation == FLASH_ENGINE_QUERY ? command->length * 2 : command->length;
    if((command->operation == FLASH_ENGINE_PROGRAM || command->operation == FLASH_ENGINE_QUERY) &&
       ((command->source < (uintptr_t)worker + sizeof worker &&
         (uintptr_t)worker < command->source + sourceLength) ||
        (command->source < (uintptr_t)command + sizeof *command &&
         (uintptr_t)command < command->source + sourceLength))) {
        return FLASH_ENGINE_RANGE;
    }
    for(unsigned i = 0; i < sizeof FlashBlob; ++i) {
        ((volatile uint8_t*)worker)[i] = FlashBlob[i];
    }
    return ((int32_t(*)(FlashCommand*))(uintptr_t)worker)(command);
}
#endif
int32_t FlashEngineRun(const FlashDevice* device, FlashCommand* command) {
    if(FlashEngineValidate(device) || !command || command->operation > FLASH_ENGINE_QUERY) {
        return FLASH_ENGINE_RANGE;
    }
    if(command->operation != FLASH_ENGINE_IDENTIFY && command->operation != FLASH_ENGINE_QUERY &&
       !IsRangeWithin(device->ownedBegin, device->ownedEnd, command->address, command->length)) {
        return FLASH_ENGINE_RANGE;
    }
    if((command->operation == FLASH_ENGINE_IDENTIFY && command->reserved > 1) ||
       (command->operation == FLASH_ENGINE_QUERY &&
        (command->reserved > 2 || command->length < 0x50 || command->length > 256 ||
         (device->width == 2 && !command->reserved) ||
         !IsRangeWithin(0x400, device->ramEnd, command->source, command->length * 2)))) {
        return FLASH_ENGINE_RANGE;
    }
    if(command->operation == FLASH_ENGINE_ERASE) {
        FlashSector sector;
        if(FlashEngineSector(device, command->address, &sector) ||
           command->address != sector.begin || command->length != sector.end - sector.begin) {
            return FLASH_ENGINE_RANGE;
        }
    }
    if(command->operation == FLASH_ENGINE_PROGRAM) {
        if(!IsRangeWithin(0x400, device->ramEnd, command->source, command->length)) {
            return FLASH_ENGINE_RANGE;
        }
        const uint8_t* source = (const uint8_t*)(uintptr_t)command->source;
        const volatile uint8_t* target = (const volatile uint8_t*)(uintptr_t)command->address;
#ifndef FLASH_ENGINE_HOST
        /* Validate the entire request before issuing its first program pulse. */
        for(uint32_t i = 0; i < command->length; ++i) {
            if((source[i] & target[i]) != source[i]) {
                return FLASH_ENGINE_BITS;
            }
        }
#else
        (void)source;
        (void)target;
#endif
    }
    command->base = device->base;
    command->family = device->family;
    command->width = device->width;
    command->commandMask = device->commandMask;
    command->unlock1 = device->unlock1;
    command->unlock2 = device->unlock2;
#ifdef FLASH_ENGINE_HOST
    return FlashEngineHostRun(command);
#else
    uint32_t stackMarker;
    if((uintptr_t)&stackMarker > device->ramEnd ||
       (uintptr_t)&stackMarker < device->ramEnd - 0x2800 + sizeof FlashBlob + 768) {
        return FLASH_ENGINE_RANGE;
    }
    return RunCopied(device, command);
#endif
}

int32_t FlashEngineQuery(const FlashDevice* device, uint8_t shift, void* words, uint32_t count,
                         uint16_t* lanes) {
    FlashCommand command = {0};
    command.operation = FLASH_ENGINE_QUERY;
    command.reserved = shift;
    command.source = (uintptr_t)words;
    command.length = count;
    int32_t result = FlashEngineRun(device, &command);
    if(!result && lanes) {
        *lanes = command.status;
    }
    return result;
}

int32_t FlashEngineIdentify(const FlashDevice* device, uint16_t* manufacturer, uint16_t* part) {
    FlashCommand command = {0};
    command.operation = FLASH_ENGINE_IDENTIFY;
    int32_t result = FlashEngineRun(device, &command);
    if(!result) {
        if(manufacturer) {
            *manufacturer = command.manufacturer;
        }
        if(part) {
            *part = command.device;
        }
    }
    return result;
}

int32_t FlashEngineProgram(const FlashDevice* device, uint32_t address, const void* data,
                           uint32_t length, uint32_t polls, uint32_t* completed) {
    FlashCommand command = {0};
    command.operation = FLASH_ENGINE_PROGRAM;
    command.address = address;
    command.source = (uintptr_t)data;
    command.length = length;
    command.polls = polls;
    int32_t result = FlashEngineRun(device, &command);
    if(completed) {
        *completed = command.completed;
    }
    return result;
}

int32_t FlashEngineErase(const FlashDevice* device, uint32_t address, uint32_t polls) {
    FlashSector sector;
    if(FlashEngineSector(device, address, &sector)) {
        return FLASH_ENGINE_RANGE;
    }
    FlashCommand command = {0};
    command.operation = FLASH_ENGINE_ERASE;
    command.address = address;
    command.length = sector.end - sector.begin;
    command.polls = polls;
    return FlashEngineRun(device, &command);
}
