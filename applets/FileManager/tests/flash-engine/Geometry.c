#include "FlashEngine.h"
#include <assert.h>
#include <stdio.h>
static unsigned calls;

int32_t FlashEngineHostRun(FlashCommand* command) {
    ++calls;
    command->completed = command->length;
    return 0;
}

static void CheckGeometry(FlashDevice* device) {
    assert(!FlashEngineValidate(device));
    FlashSector sector;
    uint32_t cursor = device->base;
    for(unsigned r = 0; r < device->regionCount; ++r) {
        for(unsigned i = 0; i < device->regions[r].count; ++i) {
            unsigned length = device->regions[r].size;
            assert(!FlashEngineSector(device, cursor, &sector) && sector.begin == cursor &&
                   sector.end == cursor + length);
            assert(!FlashEngineSector(device, cursor + length - 1, &sector) &&
                   sector.begin == cursor && sector.end == cursor + length);
            cursor += length;
        }
    }
    assert(cursor == device->base + device->capacity);
    assert(FlashEngineSector(device, cursor, &sector) == FLASH_ENGINE_RANGE);
    assert(FlashEngineSector(device, device->base - 1, &sector) == FLASH_ENGINE_RANGE);
}

int main(void) {
    FlashDevice device = {0};
    device.base = 0x400000;
    device.ramEnd = 0x80000;
    device.family = 1;
    device.width = 1;
    device.commandMask = 255;
    device.regionCount = 4;
    device.ownedBegin = 0x408000;
    for(unsigned size = 0x80000; size <= 0x100000; size *= 2) {
        device.capacity = size;
        device.ownedEnd = device.base + size;
        device.regions[0] = (FlashRegion){0, 1, 0x4000};
        device.regions[1] = (FlashRegion){0x4000, 2, 0x2000};
        device.regions[2] = (FlashRegion){0x8000, 1, 0x8000};
        device.regions[3] = (FlashRegion){0x10000, size / 0x10000 - 1, 0x10000};
        CheckGeometry(&device);
    }
    device.regions[2] = (FlashRegion){0x8000, 1, 0x18000};
    device.regions[3] = (FlashRegion){0x20000, 7, 0x20000};
    CheckGeometry(&device);
    device.regionCount = 2;
    device.regions[0] = (FlashRegion){0, 8, 0x2000};
    device.regions[1] = (FlashRegion){0x10000, 15, 0x10000};
    CheckGeometry(&device);
    device.capacity = 0x400000;
    device.ownedEnd = 0x800000;
    device.regions[1].count = 63;
    CheckGeometry(&device);
    device.regions[0] = (FlashRegion){0, 63, 0x10000};
    device.regions[1] = (FlashRegion){0x3f0000, 8, 0x2000};
    CheckGeometry(&device);
    FlashCommand command = {0};
    command.operation = FLASH_ENGINE_PROGRAM;
    command.address = 0x408001;
    command.source = 0x801;
    command.length = 3;
    assert(!FlashEngineRun(&device, &command) && calls == 1);
    command.length = 0xffffffff;
    assert(FlashEngineRun(&device, &command) == FLASH_ENGINE_RANGE && calls == 1);
    command.length = 1;
    command.address = 0x400000;
    assert(FlashEngineRun(&device, &command) == FLASH_ENGINE_RANGE && calls == 1);
    command.operation = FLASH_ENGINE_ERASE;
    command.address = 0x408000;
    command.length = 0x8000;
    assert(FlashEngineRun(&device, &command) == FLASH_ENGINE_RANGE &&
           calls == 1); /* shared boot sector */
    device.regions[1].offset--;
    assert(FlashEngineValidate(&device) == FLASH_ENGINE_RANGE);
    device.regions[1].offset++;
    device.regions[1].count = 0xffffffff;
    assert(FlashEngineValidate(&device) == FLASH_ENGINE_RANGE);
    puts("PASS geometry boundaries, asymmetric sectors, overflow, ownership preflight");
}
