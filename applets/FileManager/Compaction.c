#include "Compaction.h"
#include "UsbFiles.h"
#include "os3k.h"

static uint32_t Staged(const BootstrapWorkspace* w, uint32_t u, uint32_t x) {
    return u + (x < w->first ? x : (x - w->first) & (w->unit - 1));
}

/* Every active directory slot must still name the same executable at
 * the same address. A missing, extra or duplicate mapping requires INIT. */
static bool MarkUnmoved(const FirmwareLayout* f, const AppletWalkEntry* e, uint32_t* slots) {
    const volatile uint32_t* directory = (const volatile uint32_t*)(uintptr_t)f->directory;
    const volatile uint16_t* ids = (const volatile uint16_t*)(uintptr_t)f->ramIds;
    for(unsigned i = 1; i < 32; i++) {
        if(directory[i] == e->address && ids[i] == e->id && (*slots & (1u << i))) {
            *slots &= ~(1u << i);
            return true;
        }
    }
    return false;
}

/* Hash exactly the logical image recovery must reproduce. Activation retains
 * the physical order, including tombstones, until a later compaction. */
static int32_t Prepare(Compaction* plan, ArchiveService* s, uint32_t destination, uint32_t old,
                       uint32_t size) {
    *plan = (Compaction){.service = s};
    ArchiveStore* store = &s->store;
    if(store->readOnly || store->damaged || store->limit != s->workspace.scratch) {
        return ARCHIVE_STORE_CORRUPT;
    }
    DwnRecord* r = &plan->record;
    uint32_t base = store->layout.begin, u = store->limit - base;
    uint32_t heap = store->layout.ramTop;
    uint32_t crc = ~0u, sample = ~0u, worker = 0, original = 0;
    const FirmwareLayout* f = &s->firmware;
    bool keep = !destination && *(volatile uint16_t*)(uintptr_t)(f->ramInit - 2) == 0x0d89 &&
                *(volatile uint16_t*)(uintptr_t)f->ramInit == 0x2675;
    uint32_t slots = 0;
    if(keep) {
        const volatile uint32_t* directory = (const volatile uint32_t*)(uintptr_t)f->directory;
        for(unsigned i = 1; i < 32; i++) {
            if(directory[i]) {
                slots |= 1u << i;
            }
        }
    }
    AppletWalkState walk;
    AppletWalkEntry e;
    AppletWalkBegin(&store->layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&store->layout, &walk, &e)) {
        if(e.size < 140 || (e.flags >> 24) < 254) {
            return COMPACTION_LIMIT;
        }
        if(!destination &&
           !(e.id == ARCHIVE_FILE_KIND ? UsbFilesMemoryByte(e.address + 31) == 255 : e.live)) {
            continue;
        }
        if(e.live && e.address != old) {
            if(e.ram > heap - store->layout.ramBase) {
                return COMPACTION_LIMIT;
            }
            heap -= e.ram;
            keep = keep && e.address == base + r->n && MarkUnmoved(f, &e, &slots);
        }
        if(e.id == DWN_ID && e.live) {
            if(worker || e.size < 464 || *(const uint16_t*)(uintptr_t)(e.address + 252) != 0xd404) {
                return COMPACTION_LIMIT;
            }
            worker = *(const uint16_t*)(uintptr_t)(e.address + 254);
            if(!worker || worker & 1 || worker > 7168 || worker > e.size - 464) {
                return COMPACTION_LIMIT;
            }
            original = e.address - base;
            r->q = r->n;
        }
        for(uint32_t i = 0; i < e.size; i++) {
            uint8_t v = UsbFilesMemoryByte(e.address + i);
            if(e.id == DWN_ID && e.live && i >= 256 && i < 464) {
                v = 255;
            }
            if(e.address == old && i == 16) {
                v = 254;
            }
            if((r->n & 4095) < 2) {
                sample = ArchiveCRCByte(sample, v);
            }
            crc = ArchiveCRCByte(crc, v);
            r->n++;
        }
    }
    if(!worker || walk.cursor != store->append || walk.stop == APPLET_WALK_UNSAFE) {
        return COMPACTION_CHANGED;
    }
    if(destination) {
        if(destination != walk.cursor || size > store->limit - destination) {
            return COMPACTION_LIMIT;
        }
        uint32_t used, limit, slot, ram = *(const uint32_t*)(uintptr_t)(destination + 8);
        if(!UsbFilesRamTail(&used, &limit, &slot) || slot != s->firmware.ramStartup - 8 ||
           used > heap || ram > heap - used) {
            return COMPACTION_LIMIT;
        }
        uint32_t magic = 0xc0ffeead;
        for(uint32_t i = 0; i < size; i++) {
            crc = ArchiveCRCByte(crc, i < 4 ? ((uint8_t*)&magic)[i]
                                            : UsbFilesMemoryByte(destination + i));
        }
        r->n += size;
    }
    plan->oldTail = walk.cursor;
    plan->newTail = base + r->n;
    plan->changed = destination || plan->newTail != walk.cursor || store->dirty;
    if(!plan->changed) {
        return COMPACTION_NOTHING;
    }
    r->magic = DWN_MAGIC;
    r->crc = ~crc;
    r->sample = destination ? DWN_INSTALL : (~sample & 32767);
    const BootstrapWorkspace* w = &s->workspace;
    r->sites[0] = (original + 383) & ~127u;
    r->sites[1] = (r->q + 383) & ~127u;
    for(unsigned i = 0; i < 2; i++) {
        r->sites[i + 2] = Staged(w, u, r->sites[i]);
    }
    for(unsigned i = 0, j = 0; i < 2 && j < worker; i++) {
        DwnPart* part = &r->part[i];
        uint32_t x = r->q + 464 + j, y = Staged(w, u, x);
        uint32_t room = (x < w->first ? w->first : w->unit) - (y - u);
        part->length = worker - j < room ? worker - j : room;
        part->source[0] = original + 464 + j;
        part->source[1] = x;
        part->source[2] = y;
        part->crc = BootstrapCRC((const void*)(uintptr_t)(base + part->source[0]), part->length);
        j += part->length;
    }
    /* The first worker source already gives the original FM offset. Bind
     * the old chain end instead of inferring ownership from the last non-FF
     * byte (some 4 MiB Neos retain a disconnected vendor segment). */

    r->oldEnd = destination ? r->n : walk.cursor - base;
    if(!destination && store->dirty) {
        /* Unpublished native bodies begin four bytes after the scanner
         * stopped. Never treat a distant patch as part of an upload. */
        uint32_t a = walk.cursor;
        if(store->limit - a < 140 || store->cleanEnd > a + 7) {
            return COMPACTION_LIMIT;
        }
        uint32_t tag = *(const uint32_t*)(uintptr_t)a;
        uint32_t len = *(const uint32_t*)(uintptr_t)(a + 4);
        if((tag & 0xc0ffeead) != 0xc0ffeead || len < 140 || len & 1 || len > store->limit - a) {
            return COMPACTION_LIMIT;
        }
        r->oldEnd += len;
    }
    uint32_t boundary = r->oldEnd <= w->first
                            ? w->first
                            : w->first + ((r->oldEnd - w->first + w->unit - 1) & ~(w->unit - 1));
    if(boundary > u) {
        return COMPACTION_LIMIT;
    }
    for(uint32_t i = r->oldEnd; i < boundary; i++) {
        if(UsbFilesMemoryByte(base + i) != 255) {
            return COMPACTION_CHANGED;
        }
    }
    if(!destination) {
        plan->freeBytes = ArchiveStorePackedSpace(store, plan->newTail, base + boundary);
    }
    if(keep && !slots) {
        r->oldEnd |= DWN_KEEP_RAM;
    }
    r->checksum = BootstrapCRC(r, 74);
    r->commit = s->identity.device.width == 1 ? 255 : 0;
    /* A torn, unpublished descriptor can be completed only if compatible.
     * Nothing else in the reserved window may contain application bytes. */
    for(uint32_t i = original + 256; i < original + 464; i++) {
        uint32_t k = i - r->sites[0];
        uint8_t v = k < 78 ? ((uint8_t*)r)[k] : 255;
        if((UsbFilesMemoryByte(base + i) & v) != v) {
            return COMPACTION_CHANGED;
        }
    }
    return 0;
}

int32_t CompactionPrepare(Compaction* plan, ArchiveService* s) {
    return Prepare(plan, s, 0, 0, 0);
}

static int32_t Publish(Compaction* p) {
    int32_t status = BootstrapPowerCheck();
    if(status) {
        return status;
    }
    DwnRecord* r = &p->record;
    FlashDevice d = p->service->store.device;
    uint32_t a = p->service->store.layout.begin + r->sites[0], done;
    d.ownedBegin = a;
    d.ownedEnd = a + 80;
    status = FlashEngineProgram(&d, a, r, 78, 16000000, &done);
    if(status || done != 78 || BootstrapCRC((const void*)(uintptr_t)a, 74) != r->checksum ||
       *(const uint32_t*)(uintptr_t)(a + 74) != r->checksum) {
        return FLASH_ENGINE_VERIFY;
    }
    status = FlashEngineProgram(&d, a + 78, &r->commit, d.width, 16000000, &done);
    return *(const uint16_t*)(uintptr_t)(a + 78) == r->commit ? 0
           : status                                           ? status
                                                              : FLASH_ENGINE_VERIFY;
}

int32_t CompactionPublish(Compaction* plan, ArchiveProgress progress, void* context) {
    Compaction current;
    int32_t status = Prepare(&current, plan->service, 0, 0, 0);
    if(status) {
        return status;
    }
    if(current.record.checksum != plan->record.checksum) {
        return COMPACTION_CHANGED;
    }
    if(progress) {
        progress(0, 1, context);
    }
    return Publish(&current);
}

int32_t DwnInstall(ArchiveService* s, uint32_t destination, uint32_t old, uint32_t size) {
    Compaction p;
    int32_t status = Prepare(&p, s, destination, old, size);
    return status ? status : Publish(&p);
}

void CompactionStart(const ArchiveService* service) {
    uint32_t address = service->identity.device.ramEnd - 0x2800 + 16,
             top = service->identity.device.ramEnd - 16, jump = service->firmware.trampoline;
    __asm__ volatile("ori.w #0x0700,%%sr" ::: "cc", "memory");
    volatile uint16_t* code = (volatile uint16_t*)(uintptr_t)address;
    code[0] = 0x46fc;
    code[1] = 0x2700;
    code[2] = 0x2e7c;
    code[3] = top >> 16;
    code[4] = top;
    code[5] = 0x4ef9;
    code[6] = jump >> 16;
    code[7] = jump;
    __asm__ volatile("jmp (%0)" ::"a"(address) : "memory");
    __builtin_unreachable();
}
