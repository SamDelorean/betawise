#include "FirmwareDiscovery.h"
#include "BootstrapInstall.h"
#include "UsbFiles.h"

static uint16_t Read16(uint32_t address) {
    return (uint16_t)UsbFilesMemoryByte(address) << 8 | UsbFilesMemoryByte(address + 1);
}

static uint32_t Read32(uint32_t address) {
    return (uint32_t)Read16(address) << 16 | Read16(address + 2);
}

static bool IsErased(uint32_t address, uint32_t b) {
    while(address < b) {
        if(UsbFilesMemoryByte(address++) != 255) {
            return false;
        }
    }
    return true;
}

static bool IsRamTable(uint32_t address, uint32_t end) {
    return address >= 0x100 && !(address & 1) && address <= end - 128;
}

static bool ContainsRange(uint32_t address, uint32_t begin, uint32_t end, uint32_t length) {
    return !(address & 1) && address >= begin && address <= end && length <= end - address;
}

/* Early Neo SmallROM calls the copy in the final System segment.
 * Keep its entire erase sector outside the applet pool, including scratch.
 * Always return to the vendor's actual entry after recovery. */
static bool IsSystemEntry(const FirmwareLayout* firmware, const FlashDevice* device,
                          uint32_t target) {
    enum { TrailerOffset = 104, SegmentBytes = 1024, EntryBytes = 10 };
    if(ContainsRange(target, firmware->codeBegin, firmware->codeEnd, EntryBytes)) {
        return true;
    }
    uint32_t end = device->base + device->capacity;
    uint32_t descriptor = firmware->codeBegin + 0x60;
    FlashSector sector;
    if(device->ramEnd != 0x80000 || device->capacity != 0x200000 ||
       target != end - TrailerOffset || Read32(descriptor) != end - SegmentBytes ||
       Read32(descriptor + 4) != SegmentBytes || Read32(descriptor + 8) ||
       Read32(descriptor + 12) || FlashEngineSector(device, target, &sector) ||
       sector.end != end || sector.begin > end - SegmentBytes ||
       sector.begin < firmware->applets.end || sector.begin < firmware->codeEnd) {
        return false;
    }
    uint32_t internal = firmware->codeEnd - TrailerOffset;
    for(unsigned offset = 0; offset < EntryBytes; offset += 2) {
        if(Read16(target + offset) != Read16(internal + offset)) {
            return false;
        }
    }
    return true;
}

static bool VerifyNativeCaches(const FirmwareLayout* firmware) {
    unsigned count = 0;
    for(uint32_t address = firmware->codeBegin; address + 24 <= firmware->codeEnd; address += 2) {
        if(Read16(address) == 0x207c && Read32(address + 2) == firmware->ramIds + 64 &&
           Read16(address + 6) == 0x21ac && Read16(address + 8) == 16 &&
           Read16(address + 12) == 0x207c && Read32(address + 14) == firmware->ramIds + 192 &&
           Read16(address + 18) == 0x21ac && Read16(address + 20) == 128) {
            ++count;
        }
    }
    return count == 1;
}

static bool FindStartupState(FirmwareLayout* firmware) {
    unsigned init = 0, progress = 0, startup = 0;
    uint32_t heapSlot = 0;
    for(uint32_t address = firmware->codeBegin; address + 32 <= firmware->codeEnd; address += 2) {
        if(Read16(address) == 0x287c && Read32(address + 2) == firmware->directory &&
           Read16(address + 6) == 0x247c &&
           (Read32(address + 8) == firmware->directory + 128 ||
            Read32(address + 8) == firmware->directory + 136) &&
           Read16(address + 12) == 0x2c7c && IsRamTable(Read32(address + 14), firmware->ramEnd) &&
           Read16(address + 18) == 0x0c79 && Read16(address + 20) == 0x2675 &&
           IsRamTable(Read32(address + 22), firmware->ramEnd) && Read16(address + 26) == 0x6700) {
            uint32_t marker = Read32(address + 22);
            bool full = false, stack = false;
            uint32_t first =
                address >= firmware->codeBegin + 128 ? address - 128 : firmware->codeBegin;
            for(uint32_t p = first; p + 8 <= address; p += 2) {
                if(Read16(p) == 0x0c79 && Read16(p + 2) == 0x0d89 && Read32(p + 4) == marker - 2) {
                    full = true;
                }
                if(Read16(p) == 0x2e3c && Read32(p + 2) == firmware->applets.ramTop) {
                    stack = true;
                }
            }
            if(full && stack) {
                ++init;
                if(Read16(address + 32) == 0x2039) {
                    heapSlot = Read32(address + 34);
                }
                firmware->ramIds = Read32(address + 8);
                firmware->ramInit = marker;
                firmware->ramFullInit = marker - 2;
            }
        }
    }
    if(init != 1) {
        return false;
    }
    for(uint32_t address = firmware->codeBegin; address + 20 <= firmware->codeEnd; address += 2) {
        if(Read16(address) == 0x33fc && Read16(address + 2) == 0x2675 &&
           Read32(address + 4) == firmware->ramInit && Read16(address + 8) == 0x4239 &&
           Read32(address + 10) >= 0x100 && Read32(address + 10) < firmware->ramEnd) {
            if(progress && firmware->ramProgress != Read32(address + 10)) {
                return false;
            }
            ++progress;
            firmware->ramProgress = Read32(address + 10);
        }
        if(Read16(address) == 0x7cff && Read16(address + 2) == 0x287c &&
           Read32(address + 4) == firmware->directory && Read16(address + 8) == 0x0c79 &&
           Read16(address + 10) == 0xffff && IsRamTable(Read32(address + 12), firmware->ramEnd) &&
           ((address >= firmware->codeBegin + 4 && Read16(address - 4) == 0x48e7 &&
             Read16(address - 2) == 0x0308) ||
            (address >= firmware->codeBegin + 6 && Read16(address - 6) == 0x48e7 &&
             Read16(address - 4) == 0x0338 && Read16(address - 2) == 0x598f))) {
            uint32_t word = Read32(address + 12);
            bool found = false;
            for(uint32_t p = address + 16; p + 10 <= address + 120 && p + 10 <= firmware->codeEnd;
                p += 2) {
                if(Read16(p) == 0x3028 && Read16(p + 2) == 0x14 && Read16(p + 4) == 0xb079 &&
                   Read32(p + 6) == word) {
                    found = true;
                }
            }
            if(found) {
                ++startup;
                firmware->ramStartup = word;
            }
        }
    }
    return progress >= 1 && startup == 1 && firmware->ramStartup != firmware->ramInit &&
           firmware->ramProgress != firmware->ramInit &&
           firmware->ramProgress != firmware->ramStartup && heapSlot == firmware->ramStartup - 8 &&
           VerifyNativeCaches(firmware);
}

static unsigned CountSetBits(uint32_t value) {
    unsigned n = 0;
    while(value) {
        n += value & 1;
        value >>= 1;
    }
    return n;
}

bool FirmwareDiscover(const FlashDevice* device, uint32_t directory, FirmwareLayout* out) {
    if(!device || !out || FlashEngineValidate(device) || !IsRamTable(directory, device->ramEnd)) {
        return false;
    }
    FirmwareLayout firmware = {0};
    firmware.directory = directory;
    firmware.system = Read32(directory);
    firmware.ramEnd = device->ramEnd;
    uint32_t end = device->base + device->capacity;
    if(!ContainsRange(firmware.system, device->base, end, 136) ||
       Read32(firmware.system) != 0xc0ffeead || Read16(firmware.system + 20)) {
        return false;
    }
    /* The package's first descriptor locates executable main firmware. System's
     * applet-style header is interior and its ROM usage includes other segments. */
    unsigned packages = 0;
    for(uint32_t address = device->base; address + 0x70 <= end; address += 0x10000) {
        uint32_t length = Read32(address + 0x54), offset = Read32(address + 0x48);
        if((Read32(address) != 0xffffffff || Read16(address + 4) != 1) ||
           Read32(address + 0x50) != address || offset != firmware.system - address ||
           !ContainsRange(firmware.system, address, end, 136) ||
           !ContainsRange(address, device->base, end, length) || length < 136 ||
           firmware.system + 136 > address + length || Read32(firmware.system + 4) < length ||
           Read32(firmware.system + 4) > device->capacity) {
            continue;
        }
        ++packages;
        firmware.codeBegin = address;
        firmware.codeEnd = address + length;
    }
    if(packages != 1 ||
       !AppletWalkDiscover(firmware.codeBegin, firmware.codeEnd, firmware.system,
                           &firmware.applets) ||
       firmware.applets.begin < device->base || firmware.applets.end > end ||
       firmware.applets.ramTop != device->ramEnd - 0x2800 ||
       Read32(firmware.system + 8) + 4 != firmware.applets.ramBase ||
       !(firmware.applets.end <= firmware.codeBegin ||
         firmware.applets.begin >= firmware.codeEnd) ||
       !FindStartupState(&firmware)) {
        return false;
    }
    /* The second firmware segment begins immediately after the separately
     * protected SmallROM allocation. It is not itself necessarily erased. */
    firmware.smallEnd = Read32(firmware.codeBegin + 0x58);
    if(firmware.smallEnd < device->base + 0x2000 || firmware.smallEnd > device->base + 0x8000 ||
       (firmware.smallEnd & 0x1fff) ||
       !ContainsRange(firmware.smallEnd, device->base, end, Read32(firmware.codeBegin + 0x5c))) {
        return false;
    }
    BootstrapTrailer receipt;
    RecoveryBootstrapConfig config;
    bool pending = BootstrapReceipt(firmware.smallEnd, &receipt);
    bool installed = BootstrapInstalled(firmware.smallEnd, end, device->ramEnd, &receipt, &config);
    unsigned hooks = 0, best = 33;
    for(uint32_t address = device->base; address + 8 <= firmware.smallEnd; address += 2) {
        if(Read16(address) != 0x4eb9 || Read16(address + 6) != 0x4e75) {
            continue;
        }
        uint32_t current = Read32(address + 2), target = current;
        if(installed && (config.original & current) == current &&
           (current & receipt.trampoline) == receipt.trampoline) {
            target = config.original;
        }
        if(!IsSystemEntry(&firmware, device, target) ||
           Read16(target) != 0x027c || Read16(target + 2) != 0xf0ff ||
           Read16(target + 4) != 0x4ef9) {
            continue;
        }
        uint32_t warm = Read32(target + 6);
        if(!ContainsRange(warm, firmware.codeBegin, firmware.codeEnd, 18) ||
           Read16(warm) != 0x2e7c || Read32(warm + 2) != device->ramEnd - 16 ||
           Read16(warm + 6) != 0x2c7c || Read32(warm + 8) || Read16(warm + 12) != 0x4ef9 ||
           !ContainsRange(Read32(warm + 14), firmware.codeBegin, firmware.codeEnd, 2)) {
            continue;
        }
        ++hooks;
        for(uint32_t jump = firmware.smallEnd - 0x100; jump + 70 + 32 <= firmware.smallEnd;
            jump += 2) {
            if((target & jump) != jump || jump < device->base + 0x502) {
                continue;
            }
            uint32_t entry = jump - 0x502;
            if(pending) {
                if(entry != receipt.entry || jump != receipt.trampoline) {
                    continue;
                }
            } else if(!IsErased(entry, firmware.smallEnd - 32)) {
                continue;
            }
            /* A torn identification trailer is retried only while its entire
             * code window remains erased. The installer checks every desired
             * trailer bit before programming any additional byte. */
            unsigned bits = CountSetBits(target ^ jump);
            if(bits < best || (bits == best && jump > firmware.trampoline)) {
                best = bits;
                firmware.original = target;
                firmware.hookOperand = address + 2;
                firmware.trampoline = jump;
                firmware.bootstrap = entry;
            }
        }
    }
    if(hooks != 1 || best == 33) {
        return false;
    }
    *out = firmware;
    return true;
}
