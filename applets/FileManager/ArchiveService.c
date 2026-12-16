#include "ArchiveService.h"
#include "ArchiveJournal.h"
#include "UsbFiles.h"
#include "os3k.h"
#include "os3k_applet_internal.h"

static uint32_t Read32(uint32_t address) {
    uint32_t value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        value = value << 8 | UsbFilesMemoryByte(address + i);
    }
    return value;
}

static bool HasValidWorkspace(const ArchiveService* service) {
    const BootstrapWorkspace* workspace = &service->workspace;
    const FlashDevice* device = &service->identity.device;
    if(workspace->bank0 < service->firmware.applets.begin ||
       workspace->bank1 != workspace->bank0 + workspace->unit ||
       workspace->scratch != workspace->bank1 + workspace->unit ||
       workspace->scratch > workspace->end ||
       workspace->unit > workspace->end - workspace->scratch ||
       workspace->end != service->firmware.applets.end) {
        return false;
    }
    uint32_t largest = 0;
    for(unsigned i = 0; i < device->regionCount; ++i) {
        if(device->regions[i].size > largest) {
            largest = device->regions[i].size;
        }
    }
    if(workspace->unit != largest) {
        return false;
    }
    for(unsigned i = 0; i < 3; ++i) {
        FlashSector sector;
        uint32_t address = workspace->bank0 + i * workspace->unit;
        if(FlashEngineSector(device, address, &sector) || sector.begin != address ||
           sector.end - address != workspace->unit) {
            return false;
        }
    }
    /* Leave the journal prefixes unpublished forever. Even a full archive
     * chain must stop before scratch, which can contain copied live headers. */
    for(unsigned i = 0; i < 0x88; ++i) {
        if(UsbFilesMemoryByte(workspace->bank0 + i) != 255 ||
           UsbFilesMemoryByte(workspace->bank1 + i) != 255) {
            return false;
        }
    }
    return true;
}

int32_t ArchiveServiceInspect(ArchiveService* service) {
    if(!service) {
        return ARCHIVE_SETUP_INVALID;
    }
    *service = (ArchiveService){0};
    uint32_t hardware = 0;
    if(!CallSysInt(0, SYS_INT_GET_HW_LEVEL, &hardware) || (hardware != 1 && hardware != 2)) {
        return ARCHIVE_SETUP_INVALID;
    }
    const UsbLayout* native = UsbFilesLayout();
    uint32_t directory = (uintptr_t)_OS3K_AppletDirectory();
    if(!directory || native->directory != directory) {
        UsbLayout layout;
        if(!UsbLayoutDiscover(hardware, directory, &layout))
            return ARCHIVE_SETUP_INVALID;
        UsbFilesBind(&layout);
    }
    int32_t status = FlashCatalogProbe(hardware, &service->identity);
    if(status) {
        return status;
    }
    if(!FirmwareDiscover(&service->identity.device, directory, &service->firmware) ||
       native->applets.begin != service->firmware.applets.begin ||
       native->applets.end != service->firmware.applets.end) {
        return ARCHIVE_SETUP_INVALID;
    }
    BootstrapTrailer trailer;
    RecoveryBootstrapConfig config;
    if(!BootstrapInstalled(service->firmware.smallEnd,
                           service->identity.device.base + service->identity.device.capacity,
                           service->identity.device.ramEnd, &trailer, &config)) {
        uint32_t append;
        if(!AppletWalkTail(&service->firmware.applets, &append) || !append ||
           !BootstrapWorkspaceFind(&service->identity.device, &service->firmware, append,
                                   &service->workspace)) {
            return ARCHIVE_SETUP_SPACE;
        }
        return ARCHIVE_SETUP_NEEDED;
    }
    service->workspace =
        (BootstrapWorkspace){config.bank0, config.bank1, config.bank1 + config.bankSize,
                             service->firmware.applets.end, config.bankSize};
    if(!HasValidWorkspace(service)) {
        return ARCHIVE_SETUP_OVERLAP;
    }
    if(Read32(service->firmware.hookOperand) != service->firmware.trampoline) {
        return ARCHIVE_SETUP_PENDING;
    }
    FlashDevice device = service->identity.device;
    device.ownedBegin = service->firmware.applets.begin;
    device.ownedEnd = service->workspace.bank0;
    status = ArchiveStoreOpen(&service->store, &device, &service->firmware.applets,
                              service->workspace.bank0);
    if(status) {
        return status;
    }
    const RecoveryImage* current;
    status = ArchiveJournalCurrent(service, &current);
    if(status) {
        return status;
    }
    if(current && current->done) {
        return ARCHIVE_JOURNAL_PENDING;
    }
    service->store.intent = ArchiveJournalIntent;
    service->store.intentContext = service;
    return 0;
}

int32_t ArchiveServiceInstall(ArchiveService* service) {
    if(!service) {
        return ARCHIVE_SETUP_INVALID;
    }
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    int32_t status =
        BootstrapInstall(&service->identity.device, &service->firmware, &service->workspace);
    if(status) {
        return status;
    }
    return ArchiveServiceInspect(service);
}

int32_t ArchiveServiceRead(ArchiveService* service) {
    int32_t status = ArchiveServiceInspect(service);
    if(!status) {
        service->store.readOnly = true;
        return 0;
    }
    if((status != ARCHIVE_SETUP_NEEDED && status != ARCHIVE_SETUP_SPACE) ||
       !service->firmware.applets.begin ||
       service->firmware.applets.begin >= service->firmware.applets.end) {
        return status;
    }
    FlashDevice device = service->identity.device;
    device.ownedBegin = service->firmware.applets.begin;
    device.ownedEnd = service->firmware.applets.end;
    status = ArchiveStoreOpen(&service->store, &device, &service->firmware.applets,
                              service->firmware.applets.end);
    service->store.readOnly = true;
    return status;
}
