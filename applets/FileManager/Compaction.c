#include "Compaction.h"
#include "UsbFiles.h"
#include "os3k.h"

static uint32_t Staged(const BootstrapWorkspace* w, uint32_t u, uint32_t x) {
    return u + (x < w->first ? x : (x - w->first) & (w->unit - 1));
}

static void LocateWorker(DwnRecord* r, const BootstrapWorkspace* w, uint32_t base, uint32_t u,
                         uint32_t original, uint32_t worker) {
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
}

/* Use the retirement path alone. Bind the unchanged image through a
 * sector boundary so the worker has no obsolete tail or RAM work. Split
 * its code at the original boundary, even if the planned move crossed
 * a different one. The scratch record replaces the torn bytes in situ. */
static void PrepareRecycle(Compaction* plan, uint32_t original, uint32_t worker) {
    ArchiveService* service = plan->service;
    const BootstrapWorkspace* w = &service->workspace;
    uint32_t base = service->store.layout.begin, u = w->scratch - base;
    DwnRecord* r = &plan->record;
    uint32_t site = r->sites[0];
    uint32_t low = site - (r->sites[2] - u);
    uint32_t end = low ? low + w->unit : w->first;
    if(end < original + 464) {
        end += w->unit;
    }
    if(plan->changed) {
        plan->next = *r;
    }
    r->q = original;
    r->n = end;
    r->oldEnd = end | DWN_KEEP_RAM;
    r->sample = DWN_RECYCLE;
    r->sites[1] = site;
    r->part[1] = (DwnPart){0};
    LocateWorker(r, w, base, u, original, worker);
    /* The two scratch sites coincide during repair. Bind the next
     * plan in the redundant field without changing the loader ABI. */
    r->sites[2] = plan->next.checksum;
    /* Leave the scanner gate blank until commit, even at a full tail.
     * When the record is at offset zero it replaces the gate itself. */
    r->sites[0] = site == low ? UINT32_MAX : *(const uint32_t*)(uintptr_t)(base + low);
    uint32_t crc = ~0u;
    for(uint32_t i = 0; i < end; i++) {
        uint8_t value = i - site < sizeof *r ? 255 : UsbFilesMemoryByte(base + i);
        crc = ArchiveCRCByte(crc, value);
    }
    r->crc = ~crc;
    r->checksum = BootstrapCRC(r, 74);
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
    r->magic = DWN_MAGIC;
    r->crc = ~crc;
    r->sample = destination ? DWN_INSTALL : (~sample & 32767);
    const BootstrapWorkspace* w = &s->workspace;
    r->sites[0] = (original + 383) & ~127u;
    r->sites[1] = (r->q + 383) & ~127u;
    LocateWorker(r, w, base, u, original, worker);
    /* The first worker source already gives the original FM offset. Bind
     * the old chain end instead of inferring ownership from the last non-FF
     * byte (some 4 MiB Neos retain a disconnected vendor segment). */

    r->oldEnd = destination ? r->n : walk.cursor - base;
    if(!destination && store->dirty) {
        uint32_t orphan = ArchiveStoreOrphanSize(store);
        if(!orphan || walk.cursor != store->append) {
            return COMPACTION_LIMIT;
        }
        r->oldEnd += orphan;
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
    /* Reuse compatible prefixes directly. Never recycle a committed
     * record or non-reserved data. Activation must not silently turn
     * into repair after accepting an upload. */
    bool residue = false, compatible = true;
    for(uint32_t i = original + 256; i < original + 464; i++) {
        uint32_t k = i - r->sites[0];
        uint8_t value = UsbFilesMemoryByte(base + i);
        if(value == 255) {
            continue;
        }
        if(k >= sizeof *r) {
            return COMPACTION_CHANGED;
        }
        residue = true;
        if(k >= 78 || (value & ((uint8_t*)r)[k]) != ((uint8_t*)r)[k]) {
            compatible = false;
        }
    }
    if(residue && (!compatible || !plan->changed)) {
        const DwnRecord* prior = (const DwnRecord*)(uintptr_t)(base + r->sites[0]);
        if(destination || (prior->magic == DWN_MAGIC && prior->commit == r->commit &&
                           BootstrapCRC(prior, 74) == prior->checksum)) {
            return COMPACTION_CHANGED;
        }
        PrepareRecycle(plan, original, worker);
    } else if(!plan->changed) {
        return COMPACTION_NOTHING;
    }
    return 0;
}

int32_t CompactionPrepare(Compaction* plan, ArchiveService* s) {
    return Prepare(plan, s, 0, 0, 0);
}

/* Until commit the original sector is authoritative. Copy every byte
 * except the scanner gate and record through RAM, with verified writes.
 * Always erase scratch first, even after a blank-looking erase cut. */
static int32_t StageRecycle(FlashDevice* device, const BootstrapWorkspace* w, const DwnRecord* r) {
    uint32_t offset = r->sites[3] - (w->scratch - device->ownedBegin);
    uint32_t source = device->ownedBegin + r->sites[1] - offset;
    uint32_t size = source == device->ownedBegin ? w->first : w->unit;
    device->ownedBegin = w->scratch;
    device->ownedEnd = w->end;
    FlashCommand erase = {.operation = FLASH_ENGINE_ERASE,
                          .address = w->scratch,
                          .length = w->unit,
                          .polls = 16000000};
    int32_t status = FlashEngineRun(device, &erase);
    if(status || erase.completed != w->unit) {
        return status ? status : FLASH_ENGINE_VERIFY;
    }
    uint8_t buffer[256] __attribute__((aligned(2)));
    for(uint32_t i = 0; i < size;) {
        uint32_t count = size - i < sizeof buffer ? size - i : sizeof buffer;
        for(uint32_t j = 0; j < count; j++) {
            uint32_t x = i + j;
            buffer[j] = x < 4 || x - offset < sizeof *r ? 255 : UsbFilesMemoryByte(source + x);
        }
        uint32_t done;
        status = FlashEngineProgram(device, w->scratch + i, buffer, count, 16000000, &done);
        if(status || done != count) {
            return status ? status : FLASH_ENGINE_VERIFY;
        }
        i += count;
    }
    return BootstrapPowerCheck();
}

static int32_t Publish(Compaction* p) {
    int32_t status = BootstrapPowerCheck();
    if(status) {
        return status;
    }
    DwnRecord* r = &p->record;
    FlashDevice d = p->service->store.device;
    bool recycle = r->sample == DWN_RECYCLE;
    uint32_t a = p->service->store.layout.begin + r->sites[recycle ? 3 : 0], done;
    if(recycle) {
        status = StageRecycle(&d, &p->service->workspace, r);
        if(status) {
            return status;
        }
    }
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
    status = Publish(&current);
    if(!status && current.record.sample == DWN_RECYCLE) {
        *DWN_NEXT(plan->service->identity.device.ramEnd) = current.next;
    }
    return status;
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
