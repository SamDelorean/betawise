#include "FlashCatalog.h"
#include <stddef.h>

static void InitializeIdentity(FlashIdentity* i, uint8_t width, uint32_t ramEnd) {
    uint8_t* p = (uint8_t*)i;
    for(unsigned n = 0; n < sizeof *i; ++n) {
        p[n] = 0;
    }
    i->device.base = 0x400000;
    i->device.ramEnd = ramEnd;
    i->device.width = width;
    i->device.ownedBegin = i->device.ownedEnd = 0x400000;
    i->device.commandMask = 0xff;
}

static void SetRegionOffsets(FlashDevice* device) {
    uint32_t offset = 0;
    for(unsigned i = 0; i < device->regionCount; ++i) {
        device->regions[i].offset = offset;
        for(uint32_t n = 0; n < device->regions[i].count; ++n) {
            offset += device->regions[i].size;
        }
    }
}

static void ReverseBootRegions(FlashDevice* device) {
    for(unsigned i = 0; i < device->regionCount / 2; ++i) {
        unsigned j = device->regionCount - i - 1;
        uint32_t count = device->regions[i].count, size = device->regions[i].size;
        device->regions[i].count = device->regions[j].count;
        device->regions[i].size = device->regions[j].size;
        device->regions[j].count = count;
        device->regions[j].size = size;
    }
    SetRegionOffsets(device);
}

int32_t FlashCatalogLegacy(uint16_t manufacturer, uint16_t part, uint8_t width, uint8_t idShift,
                           uint32_t ramEnd, FlashIdentity* out) {
    if(!out || (width != 1 && width != 2) || idShift > 1) {
        return FLASH_ENGINE_RANGE;
    }
    InitializeIdentity(out, width, ramEnd);
    out->manufacturer = manufacturer;
    out->part = part;
    FlashDevice* device = &out->device;
    unsigned sectorMap = 0, topBoot = 0;
    uint32_t capacity = 0;
    if(manufacturer == 0x89) {
        device->family = FLASH_ENGINE_INTEL;
        capacity = 0x100000;
        if((width == 1 && (part == 0x99 || part == 0x9d)) || (width == 2 && part == 0x889d)) {
            sectorMap = 3;
        } else if((width == 1 && (part == 0xd2 || part == 0xd3 || part == 0x92 || part == 0x93)) ||
                  (width == 2 && (part == 0x8892 || part == 0x8893))) {
            sectorMap = 4;
            topBoot = part == 0xd2 || part == 0x92 || part == 0x8892;
        }
    } else if(manufacturer == 1 || manufacturer == 0x20 || manufacturer == 4) {
        device->family = FLASH_ENGINE_AMD;
        if(width == 1 &&
           ((part == 0xb6 && manufacturer != 0x20) || (part == 0xeb && manufacturer == 0x20))) {
            sectorMap = 1;
            capacity = 0x80000;
        } else if((width == 1 && ((part == 0x37 && manufacturer != 0x20) ||
                                  (part == 0xdc && manufacturer == 0x20) || part == 0x5b)) ||
                  (width == 2 && part == 0x225b)) {
            sectorMap = 1;
            capacity = 0x100000;
        } else if(width == 2 && (part == 0x2249 || (manufacturer == 1 && part == 0x22c4))) {
            sectorMap = 1;
            capacity = 0x200000;
            topBoot = part == 0x22c4;
        } else if(width == 2 && manufacturer == 0x20 && (part == 0x2257 || part == 0x2256)) {
            sectorMap = 4;
            capacity = 0x400000;
            topBoot = part == 0x2256;
        }
        device->unlock1 = width == 2 || idShift ? 0xaaa : 0x555;
        device->unlock2 = width == 2 ? 0x554 : idShift ? 0x555 : 0x2aa;
    }
    if(!sectorMap) {
        return FLASH_ENGINE_DEVICE;
    }
    device->capacity = capacity;
    if(sectorMap == 1) {
        device->regionCount = 4;
        device->regions[0] = (FlashRegion){0, 1, 0x4000};
        device->regions[1] = (FlashRegion){0, 2, 0x2000};
        device->regions[2] = (FlashRegion){0, 1, 0x8000};
        device->regions[3] = (FlashRegion){0, (capacity >> 16) - 1, 0x10000};
    } else if(sectorMap == 3) {
        device->regionCount = 4;
        device->regions[0] = (FlashRegion){0, 1, 0x4000};
        device->regions[1] = (FlashRegion){0, 2, 0x2000};
        device->regions[2] = (FlashRegion){0, 1, 0x18000};
        device->regions[3] = (FlashRegion){0, 7, 0x20000};
    } else {
        device->regionCount = 2;
        device->regions[0] = (FlashRegion){0, 8, 0x2000};
        device->regions[1] = (FlashRegion){0, (capacity >> 16) - 1, 0x10000};
    }
    SetRegionOffsets(device);
    if(topBoot) {
        ReverseBootRegions(device);
    }
    return FlashEngineValidate(device);
}

static uint16_t ReadQueryWord(const uint8_t* p, unsigned index) {
    return (uint16_t)p[index * 2] << 8 | p[index * 2 + 1];
}

static unsigned ReadQueryByte(const uint8_t* p, unsigned index) {
    return ReadQueryWord(p, index) & 255;
}

static unsigned ReadQueryLittle16(const uint8_t* p, unsigned index) {
    return ReadQueryByte(p, index) | (ReadQueryByte(p, index + 1) << 8);
}

int32_t FlashCatalogCFI(const uint8_t* q, uint16_t count, uint8_t width, uint8_t shift,
                        uint16_t lanes, uint32_t ramEnd, FlashIdentity* out) {
    if(!q || !out || count < 0x50 || count > 256 || (width != 1 && width != 2) || shift > 2 ||
       (width == 2 && !shift) || (lanes != 0xff && lanes != 0xffff) ||
       (width == 1 && lanes != 0xff) || ReadQueryByte(q, 0x10) != 'Q' ||
       ReadQueryByte(q, 0x11) != 'R' || ReadQueryByte(q, 0x12) != 'Y') {
        return FLASH_ENGINE_DEVICE;
    }
    InitializeIdentity(out, width, ramEnd);
    FlashDevice* device = &out->device;
    unsigned command = ReadQueryLittle16(q, 0x13), exponent = ReadQueryByte(q, 0x27),
             regions = ReadQueryByte(q, 0x2c);
    unsigned factor = lanes == 0xffff ? 2 : 1;
    if(exponent < 19 || exponent > 22 || !regions || regions > 4 ||
       ReadQueryLittle16(q, 0x28) > 2) {
        return FLASH_ENGINE_DEVICE;
    }
    if(command == 1) {
        device->family = FLASH_ENGINE_INTEL;
    } else if(command == 2 || command == 4) {
        device->family = FLASH_ENGINE_AMD;
    } else {
        return FLASH_ENGINE_DEVICE;
    }
    if(width == 2 && lanes == 0xff && ReadQueryLittle16(q, 0x28) == 0) {
        return FLASH_ENGINE_DEVICE;
    }
    if(lanes == 0xffff) {
        for(unsigned i = 0x10; i < 0x2d + regions * 4; ++i) {
            if((ReadQueryWord(q, i) >> 8) != ReadQueryByte(q, i)) {
                return FLASH_ENGINE_DEVICE;
            }
        }
    }
    device->capacity = (1u << exponent) * factor;
    device->regionCount = regions;
    device->commandMask = lanes;
    device->unlock1 = 0x555u << shift;
    device->unlock2 = width == 1 && shift ? 0x555 : 0x2aau << shift;
    for(unsigned i = 0; i < regions; ++i) {
        device->regions[i].count = ReadQueryLittle16(q, 0x2d + i * 4) + 1;
        unsigned size = ReadQueryLittle16(q, 0x2f + i * 4);
        /* No fitted part needs the special sub-256-byte block encoding. */
        if(!size) {
            return FLASH_ENGINE_DEVICE;
        }
        device->regions[i].size = (uint32_t)size * 256 * factor;
    }
    SetRegionOffsets(device);
    if(FlashEngineValidate(device)) {
        return FLASH_ENGINE_DEVICE;
    }
    if(regions > 1) {
        unsigned pri = ReadQueryLittle16(q, 0x15);
        /* AMD/ST PRI gives boot orientation; do not assume CFI descriptor
         * order is ascending physical address on a top-boot device. */
        if(device->family != FLASH_ENGINE_AMD || pri > count - 16u ||
           ReadQueryByte(q, pri) != 'P' || ReadQueryByte(q, pri + 1) != 'R' ||
           ReadQueryByte(q, pri + 2) != 'I' || ReadQueryByte(q, pri + 3) != '1' ||
           ReadQueryByte(q, pri + 4) < '0' || ReadQueryByte(q, pri + 4) > '9' ||
           (ReadQueryByte(q, pri + 15) != 2 && ReadQueryByte(q, pri + 15) != 3)) {
            return FLASH_CATALOG_ORIENTATION;
        }
        if(lanes == 0xffff) {
            for(unsigned i = pri; i <= pri + 15; ++i) {
                if((ReadQueryWord(q, i) >> 8) != ReadQueryByte(q, i)) {
                    return FLASH_ENGINE_DEVICE;
                }
            }
        }
        if(ReadQueryByte(q, pri + 15) == 3) {
            ReverseBootRegions(device);
        }
    }
    out->queried = 1;
    out->queryShift = shift;
    return FlashEngineValidate(device);
}

static int32_t ReadDeviceId(const FlashDevice* device, unsigned shift, uint16_t* manufacturer,
                            uint16_t* part) {
    FlashCommand c = {0};
    c.operation = FLASH_ENGINE_IDENTIFY;
    c.reserved = shift;
    int32_t result = FlashEngineRun(device, &c);
    if(!result) {
        *manufacturer = c.manufacturer;
        *part = c.device;
    }
    return result;
}

static int SameGeometry(const FlashDevice* a, const FlashDevice* b) {
    if(a->capacity != b->capacity || a->family != b->family) {
        return 0;
    }
    uint32_t cursor = a->base;
    while(cursor < a->base + a->capacity) {
        FlashSector x, y;
        if(FlashEngineSector(a, cursor, &x) || FlashEngineSector(b, cursor, &y) ||
           x.begin != y.begin || x.end != y.end) {
            return 0;
        }
        cursor = x.end;
    }
    return 1;
}

int32_t FlashCatalogProbe(uint8_t hardware, FlashIdentity* out) {
    if(!out || (hardware != 1 && hardware != 2)) {
        return FLASH_ENGINE_RANGE;
    }
    FlashIdentity probe;
    InitializeIdentity(&probe, hardware == 1 ? 1 : 2, hardware == 1 ? 0x40000 : 0x80000);
    FlashDevice* device = &probe.device;
    device->capacity = 0x400000;
    device->family = FLASH_ENGINE_INTEL;
    device->commandMask = device->width == 2 ? 0xffff : 0xff;
    device->regionCount = 1;
    device->regions[0] = (FlashRegion){0, 1, 0x400000};
    uint8_t query[512];
    uint16_t lanes;
    unsigned first = hardware == 1 ? 0 : 1;
    for(unsigned shift = first; shift <= first + 1; ++shift) {
        if(!FlashEngineQuery(device, shift, query, 256, &lanes)) {
            FlashIdentity found;
            int32_t parsed =
                FlashCatalogCFI(query, 256, device->width, shift, lanes, device->ramEnd, &found);
            if(parsed && parsed != FLASH_CATALOG_ORIENTATION) {
                return FLASH_ENGINE_DEVICE;
            }
            device->family = found.device.family;
            device->commandMask = lanes;
            device->unlock1 = found.device.unlock1;
            device->unlock2 = found.device.unlock2;
            uint16_t manufacturer, part, secondManufacturer, secondPart;
            if(ReadDeviceId(device, shift - first, &manufacturer, &part) || !manufacturer ||
               manufacturer == 0xffff || !part || part == 0xffff ||
               ReadDeviceId(device, shift - first, &secondManufacturer, &secondPart) ||
               manufacturer != secondManufacturer || part != secondPart) {
                return FLASH_ENGINE_DEVICE;
            }
            FlashIdentity legacy;
            int32_t known = FlashCatalogLegacy(manufacturer, part, device->width, shift - first,
                                               device->ramEnd, &legacy);
            if(parsed == FLASH_CATALOG_ORIENTATION) {
                if(known) {
                    return FLASH_ENGINE_DEVICE;
                }
                if(!SameGeometry(&found.device, &legacy.device)) {
                    ReverseBootRegions(&found.device);
                    if(!SameGeometry(&found.device, &legacy.device)) {
                        return FLASH_ENGINE_DEVICE;
                    }
                }
            } else if(!known && !SameGeometry(&found.device, &legacy.device)) {
                return FLASH_ENGINE_DEVICE;
            }
            found.manufacturer = manufacturer;
            found.part = part;
            found.queried = 1;
            found.queryShift = shift;
            *out = found;
            return 0;
        }
    }
    for(unsigned shift = 0; shift <= 1; ++shift) {
        for(unsigned family = 1; family <= 2; ++family) {
            device->family = family;
            device->unlock1 = hardware == 2 || shift ? 0xaaa : 0x555;
            device->unlock2 = hardware == 2 ? (shift ? 0xaaa : 0x554) : shift ? 0x555 : 0x2aa;
            uint16_t manufacturer, part;
            if(!ReadDeviceId(device, shift, &manufacturer, &part) &&
               !FlashCatalogLegacy(manufacturer, part, device->width, shift, device->ramEnd, out)) {
                return 0;
            }
        }
    }
    return FLASH_ENGINE_DEVICE;
}
