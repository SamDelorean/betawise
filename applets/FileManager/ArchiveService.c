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

/* A disconnected compatibility segment can lie inside the applet pool.
 * Only skip bytes declared by the system package, never a guessed offset
 * or anything in the scratch sector. Keep the normal append limit intact. */
static bool GapAccounted(const ArchiveService* service) {
    const ArchiveStore* store = &service->store;
    uint32_t a = store->cleanEnd;
    /* An abandoned installation can coexist with a cut while staging
     * its descriptor repair. Account only for a bounded native orphan. */
    if(store->dirty) {
        uint32_t orphan = ArchiveStoreOrphanSize(store);
        if(!orphan) {
            return false;
        }
        a = store->append + orphan;
        while(a < store->limit && UsbFilesMemoryByte(a) == 255) {
            a++;
        }
    }
    if(a == store->limit) {
        return true;
    }
    uint32_t package = service->firmware.codeBegin;
    for(unsigned offset = 0x60; offset < 0x70; offset += 8) {
        uint32_t start = Read32(package + offset), length = Read32(package + offset + 4);
        if(!length || start < store->append || start > a || length > store->limit - start ||
           start + length <= a) {
            continue;
        }
        a = start + length;
        while(a < store->limit && UsbFilesMemoryByte(a) == 255) {
            a++;
        }
        if(a == store->limit) {
            return true;
        }
    }
    return false;
}

/* A torn final erase can destroy the last descriptor. Never infer ownership
 * from the bytes in scratch. Require a clean gap and a complete native chain
 * including the running manager, and refuse any committed recovery record. */
static bool CanClean(const ArchiveService* service) {
    const ArchiveStore* store = &service->store;
    if(store->damaged || !GapAccounted(service)) {
        return false;
    }
    bool manager = false;
    AppletWalkState walk;
    AppletWalkEntry entry;
    AppletWalkBegin(&store->layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&store->layout, &walk, &entry)) {
        if(entry.live && entry.id == DWN_ID) {
            manager = true;
        }
    }
    if(!manager || walk.cursor != store->append || walk.stop == APPLET_WALK_UNSAFE) {
        return false;
    }
    for(uint32_t a = store->layout.begin; a < service->workspace.end; a += 128) {
        const DwnRecord* r = (const DwnRecord*)(uintptr_t)a;
        if(r->magic == DWN_MAGIC && r->commit == (store->device.width == 1 ? 255 : 0) &&
           BootstrapCRC(r, 74) == r->checksum) {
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
       !BootstrapWorkspaceLocate(d, f, append, config.end, &service->workspace) ||
       config.original != f->original ||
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
    AppletLayout layout = f->applets;
    bool dirty = false;
    for(uint32_t a = device.ownedEnd; a < config.end; a += 4) {
        if(Read32(a) != 0xffffffff) {
            dirty = true;
            /* The usual append gate at limit is unavailable until cleanup. */
            layout.end = device.ownedEnd;
            break;
        }
    }
    status = ArchiveStoreOpen(&service->store, &device, &layout, device.ownedEnd);
    if(status) {
        return status;
    }
    uint32_t release = BootstrapRelease(&trailer);
    if(!release || release > BOOTSTRAP_RELEASE) {
        return BOOTSTRAP_INCOMPATIBLE;
    }
    if(dirty) {
        service->store.readOnly = true;
        if(service->store.append != append || !CanClean(service)) {
            return ARCHIVE_SETUP_OVERLAP;
        }
        return ARCHIVE_SETUP_CLEANUP;
    }
    return release < BOOTSTRAP_RELEASE ? ARCHIVE_SETUP_UPGRADE : 0;
}

/* Only a user-confirmed operation may reclaim the reservation. Recheck
 * after the prompt and bound the erase capability to this one sector. */
int32_t ArchiveServiceCleanup(ArchiveService* service) {
    int32_t status = ArchiveServiceInspect(service);
    if(status != ARCHIVE_SETUP_CLEANUP) {
        return status;
    }
    status = BootstrapPowerCheck();
    if(status) {
        return status;
    }
    FlashDevice d = service->identity.device;
    d.ownedBegin = service->workspace.scratch;
    d.ownedEnd = service->workspace.end;
    FlashCommand cmd = {.operation = FLASH_ENGINE_ERASE,
                        .address = d.ownedBegin,
                        .length = d.ownedEnd - d.ownedBegin,
                        .polls = 16000000};
    status = FlashEngineRun(&d, &cmd);
    if(status || cmd.completed != cmd.length) {
        return status ? status : FLASH_ENGINE_VERIFY;
    }
    status = ArchiveServiceInspect(service);
    return status == ARCHIVE_SETUP_CLEANUP ? FLASH_ENGINE_VERIFY : status;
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
       status == ARCHIVE_SETUP_CLEANUP || status == BOOTSTRAP_INCOMPATIBLE) {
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
