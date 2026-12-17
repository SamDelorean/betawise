#include "Platform.h"
#include "ArchiveService.h"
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

int32_t ArchiveServiceInspect(ArchiveService* service) {
    if(!service) {
        return ARCHIVE_SETUP_INVALID;
    }
    *service = (ArchiveService){0};
    uint32_t hardware = 0;
    if(!CallSysInt(0, SYS_INT_GET_HW_LEVEL, &hardware) || !FM_SUPPORTS(hardware)) {
        return ARCHIVE_SETUP_INVALID;
    }
    const UsbLayout* native = UsbFilesLayout();
    uint32_t directory = (uintptr_t)_OS3K_AppletDirectory();
    if(!directory || native->directory != directory) {
        UsbLayout layout;
        if(!UsbLayoutDiscover(hardware, directory, &layout)) {
            return ARCHIVE_SETUP_INVALID;
        }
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
    DwnConfig config;
    if(!BootstrapInstalled(service->firmware.smallEnd,
                           service->identity.device.base + service->identity.device.capacity,
                           service->identity.device.ramEnd, &trailer, &config)) {
        uint32_t append;
        if(!AppletWalkTail(&service->firmware.applets, &append) || !append ||
           !BootstrapWorkspaceFind(&service->identity.device, &service->firmware, append,
                                   &service->workspace)) {
            return ARCHIVE_SETUP_SPACE;
        }
        FlashDevice pool = service->identity.device;
        pool.ownedBegin = service->firmware.applets.begin;
        pool.ownedEnd = service->workspace.scratch;
        status =
            ArchiveStoreOpen(&service->store, &pool, &service->firmware.applets, pool.ownedEnd);
        return status ? status : ARCHIVE_SETUP_NEEDED;
    }
    FirmwareLayout* f = &service->firmware;
    FlashDevice* d = &service->identity.device;
    uint32_t append;
    if(!AppletWalkTail(&f->applets, &append) || !append ||
       !BootstrapWorkspaceFind(d, f, append, &service->workspace) ||
       config.begin != f->applets.begin || config.end != service->workspace.end ||
       config.unit != service->workspace.unit || config.first != service->workspace.first ||
       config.directory != f->directory || config.ids != f->ramIds || config.init != f->ramInit ||
       config.startup != f->ramStartup || config.progress != f->ramProgress ||
       config.ramBase != f->applets.ramBase || config.family != d->family ||
       config.width != d->width || config.mask != d->commandMask || config.unlock1 != d->unlock1 ||
       config.unlock2 != d->unlock2) {
        return ARCHIVE_SETUP_OVERLAP;
    }
    if(Read32(service->firmware.hookOperand) != service->firmware.trampoline) {
        return ARCHIVE_SETUP_PENDING;
    }
    FlashDevice device = service->identity.device;
    device.ownedBegin = service->firmware.applets.begin;
    device.ownedEnd = service->workspace.scratch;
    status = ArchiveStoreOpen(&service->store, &device, &service->firmware.applets,
                              service->workspace.scratch);
    if(status) {
        return status;
    }
    uint32_t release = BootstrapRelease(&trailer);
    if(!release || release > BOOTSTRAP_RELEASE) {
        return BOOTSTRAP_INCOMPATIBLE;
    }
    return release < BOOTSTRAP_RELEASE ? ARCHIVE_SETUP_UPGRADE : 0;
}

int32_t ArchiveServiceInstall(ArchiveService* service) {
    if(!service) {
        return ARCHIVE_SETUP_INVALID;
    }
    if(service->store.readOnly) {
        return ARCHIVE_STORE_READ_ONLY;
    }
    /* Recheck geometry and installation state after a potentially long confirmation. */
    int32_t status = ArchiveServiceInspect(service);
    if(status != ARCHIVE_SETUP_NEEDED && status != ARCHIVE_SETUP_PENDING &&
       status != ARCHIVE_SETUP_UPGRADE) {
        return status;
    }
    status = BootstrapInstall(&service->identity.device, &service->firmware, &service->workspace);
    if(status) {
        return status;
    }
    return ArchiveServiceInspect(service);
}

int32_t ArchiveServiceRead(ArchiveService* service) {
    int32_t status = ArchiveServiceInspect(service);
    if(!status || status == ARCHIVE_SETUP_NEEDED || status == ARCHIVE_SETUP_UPGRADE ||
       status == BOOTSTRAP_INCOMPATIBLE) {
        service->store.readOnly = true;
        return 0;
    }
    if(status != ARCHIVE_SETUP_SPACE || !service->firmware.applets.begin ||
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
