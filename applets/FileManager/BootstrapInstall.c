#include "Platform.h"
#include "BootstrapInstall.h"
#include "UsbFiles.h"
#ifndef BOOTSTRAP_INSTALL_HOST
#include "BootstrapBlob.h"
#include "os3k_power.h"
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
    return trailer->magic == BOOTSTRAP_TRAILER_MAGIC && trailer->version == BOOTSTRAP_GATE_ABI &&
           (trailer->bytes == 1282 || trailer->bytes == 1918) &&
           trailer->entry == end - 104 - trailer->bytes && trailer->config == end - 96 &&
           trailer->trampoline == end - 104 && trailer->checksum == MemoryCRC(end - 32, 28);
}

enum { GATE_FRAME = 10, GATE_TEST = 12 };

static unsigned GateSize(const BootstrapTrailer* t) {
    return t->bytes == 1918 ? 58 : 34;
}

static unsigned SlotSize(const BootstrapTrailer* t) {
    return t->bytes == 1918 ? 372 : 380;
}

static uint32_t Read16(uint32_t a) {
    return ((uint32_t)UsbFilesMemoryByte(a) << 8) | UsbFilesMemoryByte(a + 1);
}

/* Highest published replacement wins. Never interpret an inactive
 * displacement, including after a power cut during its programming. */
static uint32_t ActiveSlot(const BootstrapTrailer* t) {
    unsigned size = GateSize(t);
    if(size != 34 && size != 58) {
        return 0;
    }
    for(unsigned i = GATE_FRAME; i < size; i += GATE_TEST) {
        uint32_t ext = t->entry + i + 8;
        if(!Read16(ext + 2)) {
            uint32_t slot = t->entry + size + (size - i) / GATE_TEST * SlotSize(t);
            return ext + Read16(ext) == slot ? slot : 0;
        }
    }
    return t->entry + size;
}

uint32_t BootstrapRelease(const BootstrapTrailer* t) {
    uint32_t slot = t->version ? ActiveSlot(t) : 0;
    return slot ? ReadFlash32(slot + SlotSize(t) - 8) : 0;
}

static bool ValidSlot(const BootstrapTrailer* t, uint32_t ramEnd) {
    uint32_t slot = ActiveSlot(t);
    unsigned size = SlotSize(t);
    if((FM_HARDWARE && ramEnd != FM_RAM_END) ||
       !slot || t->bytes != BOOTSTRAP_DISTANCE(ramEnd) || !BootstrapRelease(t) ||
       BootstrapRelease(t) == UINT32_MAX ||
       ReadFlash32(slot + size - 4) != MemoryCRC(slot, size - 4)) {
        return false;
    }
#ifndef BOOTSTRAP_INSTALL_HOST
    const uint8_t* gate = FM_NEO_RAM(ramEnd) ? Gate5 : Gate3;
    for(unsigned i = 0; i < GateSize(t); ++i) {
        if(i >= GATE_FRAME && (i - GATE_FRAME) % GATE_TEST >= 8) {
            continue;
        }
        if(UsbFilesMemoryByte(t->entry + i) != gate[i]) {
            return false;
        }
    }
    if(BootstrapRelease(t) == BOOTSTRAP_RELEASE) {
        unsigned off = FM_NEO_RAM(ramEnd) ? Original5 : Original3;
        const uint8_t* body = FM_NEO_RAM(ramEnd) ? Slot5 : Slot3;
        for(unsigned i = 0; i < size - 8; i++) {
            if((i >= off && i < off + 4) || (i >= off + 6 && i < off + 18)) {
                continue;
            }
            if(UsbFilesMemoryByte(slot + i) != body[i]) {
                return false;
            }
        }
        if(ReadFlash32(slot + off) != ReadFlash32(t->config + 8) ||
           ReadFlash32(slot + off + 6) != ReadFlash32(t->config) ||
           ReadFlash32(slot + off + 10) != ReadFlash32(t->config + 4) ||
           ReadFlash32(slot + off + 14) != MemoryCRC(t->config, 8)) {
            return false;
        }
    }
#endif
    return true;
}

bool BootstrapInstalled(uint32_t end, uint32_t flashEnd, uint32_t ramEnd, BootstrapTrailer* trailer,
                        DwnConfig* bootConfig) {
    if(!bootConfig || !BootstrapReceipt(end, trailer) || !ValidSlot(trailer, ramEnd) ||
       UsbFilesMemoryByte(trailer->trampoline) != 0x4e ||
       UsbFilesMemoryByte(trailer->trampoline + 1) != 0xf9 ||
       ReadFlash32(trailer->trampoline + 2) != trailer->entry) {
        return false;
    }
    for(unsigned i = 0; i < sizeof *bootConfig / 4; ++i) {
        ((uint32_t*)bootConfig)[i] = ReadFlash32(trailer->config + i * 4);
    }
    return bootConfig->ramEnd == ramEnd && bootConfig->flashEnd == flashEnd &&
           bootConfig->original >= 0x408000 && bootConfig->original < flashEnd &&
           bootConfig->begin >= 0x408000 && bootConfig->begin < bootConfig->end &&
           bootConfig->end <= flashEnd && bootConfig->checksum == trailer->configCRC &&
           bootConfig->checksum == MemoryCRC(trailer->config, 60);
}

static bool IsErased(uint32_t begin, uint32_t end) {
    while(begin < end) {
        if(UsbFilesMemoryByte(begin++) != 255) {
            return false;
        }
    }
    return true;
}

bool BootstrapWorkspaceLocate(const FlashDevice* device, const FirmwareLayout* firmware,
                              uint32_t append, uint32_t installedEnd, BootstrapWorkspace* workspace) {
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
    if(installedEnd > firmware->applets.end) {
        return false;
    }
    uint32_t end = installedEnd ? installedEnd : firmware->applets.end;
    FlashSector s;
    uint32_t start = firmware->applets.begin;
    if((start & 127) || (largest & (largest - 1)) || FlashEngineSector(device, start, &s) ||
       s.begin != start) {
        return false;
    }
    uint32_t first = s.end - start;
    while(end > append) {
        if(FlashEngineSector(device, end - 1, &s) || s.begin < append || s.begin <= start) {
            return false;
        }
        uint32_t scratch = s.begin;
        if(s.end == end && end - scratch == largest && (installedEnd || IsErased(scratch, end))) {
            for(uint32_t a = start + first; a < scratch; a += largest) {
                if(FlashEngineSector(device, a, &s) || s.begin != a || s.end - a != largest) {
                    return false;
                }
            }
            *workspace = (BootstrapWorkspace){scratch, end, largest, first};
            return true;
        }
        if(installedEnd) {
            return false;
        }
        end = scratch;
    }
    return false;
}

bool BootstrapWorkspaceFind(const FlashDevice* device, const FirmwareLayout* firmware,
                            uint32_t append, BootstrapWorkspace* workspace) {
    return BootstrapWorkspaceLocate(device, firmware, append, 0, workspace);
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

/* Provisional firmware-write floor, not an estimate of VPP. Never treat
 * a missing ADC transition or an unknown chemistry as a full battery. */
int32_t BootstrapPowerCheck(void) {
    if(!GetHardwareRevision() || !BatteryDiagnostic(BATTERY_DIAG_CALIBRATION)) {
        return BOOTSTRAP_POWER_UNKNOWN;
    }
    RefreshBatteryMeasurements();
    if(GetBatteryType() > BATTERY_TYPE_ALKALINE || !BatteryDiagnostic(BATTERY_DIAG_RAW_SAMPLE) ||
       !BatteryDiagnostic(BATTERY_DIAG_NORMALIZED_SAMPLE)) {
        return BOOTSTRAP_POWER_UNKNOWN;
    }
    uint32_t mv = GetBatteryMillivolts();
    if(!mv || mv > 5500) {
        return BOOTSTRAP_POWER_UNKNOWN;
    }
    return mv < 3700 ? BOOTSTRAP_POWER_LOW : 0;
}

static void Put32(uint8_t* p, uint32_t v) {
    for(unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (24 - 8 * i));
    }
}

static void MakeSlot(uint8_t* p, const DwnConfig* config) {
    bool neo = FM_NEO_RAM(config->ramEnd);
    unsigned size = neo ? sizeof Slot5 : sizeof Slot3, off = neo ? Original5 : Original3;
    const uint8_t* body = neo ? Slot5 : Slot3;
    for(unsigned i = 0; i < size; i++) {
        p[i] = body[i];
    }
    Put32(p + off, config->original);
    Put32(p + off + 6, config->begin);
    Put32(p + off + 10, config->end);
    Put32(p + off + 14, BootstrapCRC(p + off + 6, 8));
    Put32(p + size - 8, BOOTSTRAP_RELEASE);
    Put32(p + size - 4, BootstrapCRC(p, size - 4));
}

static int32_t Activate(FlashDevice* d, const FirmwareLayout* f) {
    d->ownedBegin = f->hookOperand;
    d->ownedEnd = f->hookOperand + 4;
    int32_t status = BootstrapPowerCheck();
    if(status) {
        return status;
    }
    /* Both program units are handled by one interrupt-masked RAM call. */
    return ProgramBootstrapBytes(d, f->hookOperand, &f->trampoline, 4);
}

static int32_t Upgrade(FlashDevice* d, const BootstrapTrailer* t, const DwnConfig* config) {
    uint32_t active = ActiveSlot(t);
    d->ownedBegin = t->entry;
    d->ownedEnd = t->trampoline;
    for(unsigned i = GateSize(t); i > GATE_FRAME; i -= GATE_TEST) {
        uint32_t slot = t->entry + GateSize(t) + ((GateSize(t) - i) / GATE_TEST + 1) * SlotSize(t);
        uint32_t ext = t->entry + i - 4;
        if(slot <= active || Read16(ext + 2) == 0) {
            continue;
        }
        uint16_t words[190];
        MakeSlot((uint8_t*)words, config);
        /* Resume an interrupted identical publication. A partial write
         * incompatible with this release consumes only this one slot. */
        uint16_t delta = slot - ext, zero = 0;
        if((Read16(ext) & delta) != delta) {
            continue;
        }
        unsigned j = 0;
        for(; j < SlotSize(t); ++j) {
            uint8_t b = ((const uint8_t*)words)[j];
            if((UsbFilesMemoryByte(slot + j) & b) != b) {
                break;
            }
        }
        if(j != SlotSize(t)) {
            continue;
        }
        int32_t status = ProgramBootstrapBytes(d, slot, words, SlotSize(t));
        if(status) {
            return status;
        }
        status = ProgramBootstrapBytes(d, ext, &delta, 2);
        if(status) {
            return status;
        }
        status = BootstrapPowerCheck();
        if(status) {
            return status;
        }
        status = ProgramBootstrapBytes(d, ext + 2, &zero, 2);
        if(status) {
            return status;
        }
        return ActiveSlot(t) == slot && ValidSlot(t, d->ramEnd) ? 0 : FLASH_ENGINE_VERIFY;
    }
    return BOOTSTRAP_EXHAUSTED;
}

static int32_t InstallPowered(const FlashDevice* device, const FirmwareLayout* firmware,
                              const BootstrapWorkspace* workspace) {
    if(!device || !firmware || !workspace || FlashEngineValidate(device) ||
       (FM_HARDWARE && device->ramEnd != FM_RAM_END) ||
       (device->ramEnd != 0x40000 && device->ramEnd != 0x80000) ||
       (device->ramEnd == 0x40000
            ? (device->width != 1 || firmware->smallEnd > 0x404000 || workspace->end > 0x500000)
            : (device->width != 2 || firmware->smallEnd <= 0x404000 ||
               workspace->end > 0x800000)) ||
       firmware->trampoline != firmware->smallEnd - 104 ||
       firmware->bootstrap != firmware->trampoline - BOOTSTRAP_DISTANCE(device->ramEnd) ||
       (firmware->original & firmware->trampoline) != firmware->trampoline ||
       (ReadFlash32(firmware->hookOperand) & firmware->trampoline) != firmware->trampoline ||
       (firmware->original & ReadFlash32(firmware->hookOperand)) !=
           ReadFlash32(firmware->hookOperand)) {
        return FLASH_ENGINE_RANGE;
    }
    DwnConfig bootConfig = {firmware->applets.begin,
                            workspace->end,
                            firmware->original,
                            workspace->unit,
                            workspace->first,
                            firmware->applets.ramBase,
                            firmware->directory,
                            firmware->ramIds,
                            firmware->ramInit,
                            firmware->ramProgress,
                            firmware->ramStartup,
                            device->base + device->capacity,
                            device->unlock1,
                            device->unlock2,
                            device->commandMask,
                            device->family,
                            device->width,
                            device->ramEnd,
                            0};
    bootConfig.checksum = BootstrapCRC(&bootConfig, 60);
    BootstrapTrailer installed;
    DwnConfig existing;
    if(BootstrapInstalled(firmware->smallEnd, device->base + device->capacity, device->ramEnd,
                          &installed, &existing)) {
        if(existing.checksum != bootConfig.checksum || installed.entry != firmware->bootstrap) {
            return FLASH_ENGINE_RANGE;
        }
        uint32_t release = BootstrapRelease(&installed);
        if(!release || release > BOOTSTRAP_RELEASE) {
            return BOOTSTRAP_INCOMPATIBLE;
        }
        FlashDevice hook = *device;
        if(ReadFlash32(firmware->hookOperand) != firmware->trampoline) {
            return Activate(&hook, firmware);
        }
        if(release == BOOTSTRAP_RELEASE) {
            return 0;
        }
        return Upgrade(&hook, &installed, &existing);
    }
    if(ReadFlash32(firmware->hookOperand) != firmware->original) {
        return FLASH_ENGINE_VERIFY;
    }
    BootstrapWorkspace expected;
    /* Recheck actual native chain at the last possible point before publishing
     * the fixed workspace addresses. No caller-supplied empty-range shortcut. */
    uint32_t append;
    if(!AppletWalkTail(&firmware->applets, &append) || !append ||
       !BootstrapWorkspaceFind(device, firmware, append, &expected) ||
       expected.first != workspace->first || expected.scratch != workspace->scratch ||
       expected.end != workspace->end || expected.unit != workspace->unit) {
        return FLASH_ENGINE_RANGE;
    }
    unsigned jump = BOOTSTRAP_DISTANCE(device->ramEnd), length = jump + 72;
    uint16_t words[(1918 + 72) / 2];
    uint8_t* bytes = (uint8_t*)words;
    for(unsigned i = 0; i < length; i++) {
        bytes[i] = 255;
    }
    for(unsigned i = 0; i < 64; i++) {
        bytes[jump + 8 + i] = ((uint8_t*)&bootConfig)[i];
    }
    const uint8_t* gate = FM_NEO_RAM(device->ramEnd) ? Gate5 : Gate3;
    unsigned size = FM_NEO_RAM(device->ramEnd) ? sizeof Gate5 : sizeof Gate3;
    for(unsigned i = 0; i < size; ++i) {
        bytes[i] = gate[i];
    }
    MakeSlot(bytes + size, &bootConfig);
    bytes[jump] = 0x4e;
    bytes[jump + 1] = 0xf9;
    for(unsigned i = 0; i < 4; ++i) {
        bytes[jump + 2 + i] = (uint8_t)(firmware->bootstrap >> (24 - i * 8));
    }
    BootstrapTrailer trailer = {BOOTSTRAP_TRAILER_MAGIC,
                                BOOTSTRAP_GATE_ABI,
                                jump,
                                firmware->bootstrap,
                                firmware->smallEnd - 96,
                                firmware->trampoline,
                                bootConfig.checksum,
                                0};
    trailer.checksum = BootstrapCRC(&trailer, 28);
    /* Preflight the ENTIRE immutable installation before its first pulse. A
     * retry after an interrupted body write is legal only for identical bits. */
    for(unsigned i = 0; i < length; ++i) {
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
    status = ProgramBootstrapBytes(&owned, firmware->bootstrap, bytes, length);
    if(status) {
        return status;
    }
    BootstrapTrailer check;
    DwnConfig config;
    if(!BootstrapInstalled(firmware->smallEnd, device->base + device->capacity, device->ramEnd,
                           &check, &config)) {
        return FLASH_ENGINE_VERIFY;
    }
    if(BootstrapRelease(&check) != BOOTSTRAP_RELEASE) {
        return BOOTSTRAP_INCOMPATIBLE;
    }
    return Activate(&owned, firmware);
}

int32_t BootstrapInstall(const FlashDevice* device, const FirmwareLayout* firmware,
                         const BootstrapWorkspace* workspace) {
    int32_t status = BootstrapPowerCheck();
    if(status) {
        return status;
    }
    bool automatic = IsAutoPowerOffEnabled();
    if(automatic) {
        SetAutoPowerOffEnabled(false);
    }
    status = InstallPowered(device, firmware, workspace);
    if(automatic) {
        SetAutoPowerOffEnabled(true);
    }
    return status;
}
#endif
