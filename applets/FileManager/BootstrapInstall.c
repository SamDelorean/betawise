#include "BootstrapInstall.h"
#include "UsbFiles.h"
#ifndef BOOTSTRAP_INSTALL_HOST
#include "BootstrapBlob.h"
#endif
static uint32_t ReadFlash32(uint32_t a) {
    uint32_t v = 0;
    for(unsigned i = 0; i < 4; ++i) {
        v = v << 8 | UsbFilesMemoryByte(a + i);
    }
    return v;
}

uint32_t BootstrapCRC(const volatile void* data, uint32_t bytes) {
    const volatile uint8_t* p = data;
    uint32_t crc = 0xffffffff;
    while(bytes--) {
        crc ^= *p++;
        for(unsigned i = 0; i < 8; ++i) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
    }
    return ~crc;
}

static uint32_t MemoryCRC(uint32_t address, uint32_t length) {
#ifdef BOOTSTRAP_INSTALL_HOST
    uint32_t crc = 0xffffffff;
    while(length--) {
        crc ^= UsbFilesMemoryByte(address++);
        for(unsigned i = 0; i < 8; ++i) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
    }
    return ~crc;
#else
    return BootstrapCRC((const volatile void*)(uintptr_t)address, length);
#endif
}

bool BootstrapReceipt(uint32_t end, BootstrapTrailer* trailer) {
    if(!trailer || end < 0x402000 || end > 0x408000 || (end & 0x1fff)) {
        return false;
    }
    for(unsigned i = 0; i < sizeof *trailer / 4; ++i) {
        ((uint32_t*)trailer)[i] = ReadFlash32(end - 32 + i * 4);
    }
    return trailer->magic == BOOTSTRAP_TRAILER_MAGIC && !trailer->version &&
           trailer->bytes == BOOTSTRAP_TEMPLATE_BYTES && !(trailer->entry & 1) &&
           trailer->entry >= 0x400000 && trailer->entry <= end - 32 &&
           trailer->bytes <= end - 32 - trailer->entry && trailer->config >= trailer->entry &&
           trailer->config <= trailer->entry + trailer->bytes - sizeof(RecoveryBootstrapConfig) &&
           !(trailer->config & 1) &&
           trailer->trampoline == trailer->entry + BOOTSTRAP_JUMP_OFFSET &&
           trailer->checksum == MemoryCRC(end - 32, 28);
}

bool BootstrapInstalled(uint32_t end, uint32_t flashEnd, uint32_t ramEnd, BootstrapTrailer* trailer,
                        RecoveryBootstrapConfig* bootConfig) {
    if(!bootConfig || !BootstrapReceipt(end, trailer) ||
       trailer->codeCRC != MemoryCRC(trailer->entry, trailer->bytes) ||
       UsbFilesMemoryByte(trailer->trampoline) != 0x4e ||
       UsbFilesMemoryByte(trailer->trampoline + 1) != 0xf9 ||
       ReadFlash32(trailer->trampoline + 2) != trailer->entry) {
        return false;
    }
    for(unsigned i = 0; i < sizeof *bootConfig / 4; ++i) {
        ((uint32_t*)bootConfig)[i] = ReadFlash32(trailer->config + i * 4);
    }
    return bootConfig->magic == RECOVERY_BOOTSTRAP_MAGIC && !bootConfig->version &&
           !bootConfig->observer && bootConfig->ramEnd == ramEnd &&
           bootConfig->ramEntry == ramEnd - 0x2000 && bootConfig->flashEnd == flashEnd &&
           bootConfig->original >= 0x408000 && bootConfig->original < flashEnd &&
           bootConfig->bankSize >= 0x2000 && bootConfig->bankSize <= 0x20000 &&
           bootConfig->bank0 >= end && bootConfig->bank0 <= flashEnd - bootConfig->bankSize &&
           bootConfig->bank1 >= bootConfig->bank0 + bootConfig->bankSize &&
           bootConfig->bank1 <= flashEnd - bootConfig->bankSize &&
           bootConfig->checksum == MemoryCRC(trailer->config, 40);
}

static bool IsErased(uint32_t begin, uint32_t end) {
    while(begin < end) {
        if(UsbFilesMemoryByte(begin++) != 255) {
            return false;
        }
    }
    return true;
}

bool BootstrapWorkspaceFind(const FlashDevice* device, const FirmwareLayout* firmware,
                            uint32_t append, BootstrapWorkspace* workspace) {
    if(!device || !firmware || !workspace || FlashEngineValidate(device) ||
       append < firmware->applets.begin || append > firmware->applets.end) {
        return false;
    }
    uint32_t largest = 0;
    for(unsigned i = 0; i < device->regionCount; ++i) {
        if(device->regions[i].size > largest) {
            largest = device->regions[i].size;
        }
    }
    if(largest < 0x2000 || largest > 0x20000) {
        return false;
    }
    uint32_t end = firmware->applets.end;
    FlashSector s;
    /* Top-boot parts may end in small sectors. They cannot be scratch for a
     * main-sector rewrite. Reserve them too, and find three full main sectors
     * immediately before that fringe instead of under-sizing recovery. */
    while(end > firmware->applets.begin) {
        if(FlashEngineSector(device, end - 1, &s) || s.end != end ||
           s.begin < firmware->applets.begin) {
            return false;
        }
        if(s.end - s.begin != largest) {
            end = s.begin;
            continue;
        }
        uint32_t previous = s.begin;
        uint32_t begin = end;
        bool fits = true;
        for(unsigned i = 0; i < 3; ++i) {
            if(begin <= firmware->applets.begin || FlashEngineSector(device, begin - 1, &s) ||
               s.end != begin || s.begin < firmware->applets.begin || s.end - s.begin != largest) {
                fits = false;
                break;
            }
            begin = s.begin;
        }
        if(!fits) {
            return false;
        }
        if(append > begin) {
            return false;
        }
        if(!IsErased(begin, end)) {
            end = previous;
            continue;
        }
        *workspace = (BootstrapWorkspace){begin, begin + largest, begin + largest * 2,
                                          firmware->applets.end, largest};
        return true;
    }
    return false;
}
#ifndef BOOTSTRAP_INSTALL_HOST
static int32_t ProgramBootstrapBytes(const FlashDevice* device, uint32_t a, const void* p,
                                     uint32_t n) {
    uint32_t done = 0;
    int32_t status = FlashEngineProgram(device, a, p, n, 10000000, &done);
    if(status || done != n) {
        return status ? status : FLASH_ENGINE_VERIFY;
    }
    const uint8_t* bytes = p;
    for(uint32_t i = 0; i < n; ++i) {
        if(UsbFilesMemoryByte(a + i) != bytes[i]) {
            return FLASH_ENGINE_VERIFY;
        }
    }
    return 0;
}

int32_t BootstrapInstall(const FlashDevice* device, const FirmwareLayout* firmware,
                         const BootstrapWorkspace* workspace) {
    if(!device || !firmware || !workspace || FlashEngineValidate(device) ||
       sizeof BootstrapBlob != BOOTSTRAP_TEMPLATE_BYTES ||
       firmware->bootstrap + BOOTSTRAP_TEMPLATE_BYTES > firmware->smallEnd - 32 ||
       firmware->trampoline != firmware->bootstrap + BOOTSTRAP_JUMP_OFFSET ||
       (firmware->original & firmware->trampoline) != firmware->trampoline ||
       (ReadFlash32(firmware->hookOperand) & firmware->trampoline) != firmware->trampoline ||
       (firmware->original & ReadFlash32(firmware->hookOperand)) !=
           ReadFlash32(firmware->hookOperand)) {
        return FLASH_ENGINE_RANGE;
    }
    BootstrapTrailer installed;
    RecoveryBootstrapConfig existing;
    if(BootstrapInstalled(firmware->smallEnd, device->base + device->capacity, device->ramEnd,
                          &installed, &existing)) {
        if(existing.original != firmware->original ||
           installed.trampoline != firmware->trampoline || existing.bank0 != workspace->bank0 ||
           existing.bank1 != workspace->bank1 || existing.bankSize != workspace->unit) {
            return FLASH_ENGINE_RANGE;
        }
        FlashDevice hook = *device;
        hook.ownedBegin = firmware->hookOperand;
        hook.ownedEnd = firmware->hookOperand + 4;
        return ProgramBootstrapBytes(&hook, firmware->hookOperand, &firmware->trampoline, 4);
    }
    BootstrapWorkspace expected;
    /* Recheck actual native chain at the last possible point before publishing
     * the fixed workspace addresses. No caller-supplied empty-range shortcut. */
    uint32_t append;
    if(!AppletWalkTail(&firmware->applets, &append) || !append ||
       !BootstrapWorkspaceFind(device, firmware, append, &expected) ||
       expected.bank0 != workspace->bank0 || expected.bank1 != workspace->bank1 ||
       expected.scratch != workspace->scratch || expected.end != workspace->end ||
       expected.unit != workspace->unit) {
        return FLASH_ENGINE_RANGE;
    }
    uint16_t words[(BOOTSTRAP_TEMPLATE_BYTES + 32) / 2];
    uint8_t* bytes = (uint8_t*)words;
    for(unsigned i = 0; i < sizeof BootstrapBlob; ++i) {
        bytes[i] = BootstrapBlob[i];
    }
    RecoveryBootstrapConfig bootConfig = {RECOVERY_BOOTSTRAP_MAGIC,
                                          0,
                                          firmware->original,
                                          workspace->bank0,
                                          workspace->bank1,
                                          workspace->unit,
                                          device->ramEnd - 0x2000,
                                          device->ramEnd,
                                          0,
                                          device->base + device->capacity,
                                          0};
    bootConfig.checksum = BootstrapCRC(&bootConfig, 40);
    for(unsigned i = 0; i < sizeof bootConfig; ++i) {
        bytes[BootstrapConfigOffset + i] = ((uint8_t*)&bootConfig)[i];
    }
    bytes[BOOTSTRAP_JUMP_OFFSET] = 0x4e;
    bytes[BOOTSTRAP_JUMP_OFFSET + 1] = 0xf9;
    for(unsigned i = 0; i < 4; ++i) {
        bytes[BOOTSTRAP_JUMP_OFFSET + 2 + i] = (uint8_t)(firmware->bootstrap >> (24 - i * 8));
    }
    BootstrapTrailer trailer = {BOOTSTRAP_TRAILER_MAGIC,
                                0,
                                sizeof BootstrapBlob,
                                firmware->bootstrap,
                                firmware->bootstrap + BootstrapConfigOffset,
                                firmware->trampoline,
                                BootstrapCRC(bytes, sizeof BootstrapBlob),
                                0};
    trailer.checksum = BootstrapCRC(&trailer, 28);
    /* Preflight the ENTIRE immutable installation before its first pulse. A
     * retry after an interrupted body write is legal only for identical bits. */
    for(unsigned i = 0; i < sizeof BootstrapBlob; ++i) {
        if((UsbFilesMemoryByte(firmware->bootstrap + i) & bytes[i]) != bytes[i]) {
            return FLASH_ENGINE_BITS;
        }
    }
    for(unsigned i = 0; i < sizeof trailer; ++i) {
        if((UsbFilesMemoryByte(firmware->smallEnd - 32 + i) & ((uint8_t*)&trailer)[i]) !=
           ((uint8_t*)&trailer)[i]) {
            return FLASH_ENGINE_BITS;
        }
    }
    FlashDevice owned = *device;
    owned.ownedBegin = firmware->bootstrap;
    owned.ownedEnd = firmware->smallEnd;
    int32_t status =
        ProgramBootstrapBytes(&owned, firmware->smallEnd - 32, &trailer, sizeof trailer);
    if(status) {
        return status;
    }
    status = ProgramBootstrapBytes(&owned, firmware->bootstrap, bytes, sizeof BootstrapBlob);
    if(status) {
        return status;
    }
    BootstrapTrailer check;
    RecoveryBootstrapConfig config;
    if(!BootstrapInstalled(firmware->smallEnd, device->base + device->capacity, device->ramEnd,
                           &check, &config)) {
        return FLASH_ENGINE_VERIFY;
    }
    owned.ownedBegin = firmware->hookOperand;
    owned.ownedEnd = firmware->hookOperand + 4;
    return ProgramBootstrapBytes(&owned, firmware->hookOperand, &firmware->trampoline, 4);
}
#endif
