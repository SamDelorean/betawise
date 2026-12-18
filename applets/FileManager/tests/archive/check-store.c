#include "ArchiveStore.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned char Memory[0x800000];
static unsigned calls, limit, changed;

uint8_t UsbFilesMemoryByte(uint32_t a) {
    assert(a < sizeof Memory);
    return Memory[a];
}

static uint32_t Read(uint32_t a) {
    return (uint32_t)Memory[a] << 24 | (uint32_t)Memory[a + 1] << 16 |
           (uint32_t)Memory[a + 2] << 8 | Memory[a + 3];
}

static void Put(uint32_t a, uint32_t v) {
    Memory[a] = v >> 24;
    Memory[a + 1] = v >> 16;
    Memory[a + 2] = v >> 8;
    Memory[a + 3] = v;
}

/* Independent native validator model; native acceptance also calls the actual
 * located ROM routine, so these fixtures do not replace device-level tests. */
bool AppletWalkValidate(uint32_t routine, uint32_t a, uint32_t budget) {
    assert(routine == 0x4c3248);
    uint32_t size = Read(a + 4);
    return Read(a) == 0xc0ffeead && size >= 140 && size <= 0x40000 && a + size <= 0x4c0000 &&
           Read(a + size - 4) == 0xcafefeed && Read(a + 8) <= budget && Read(a + 132) > 0 &&
           Read(a + 132) <= 0x40000;
}

int32_t ArchiveStoreHostProgram(const FlashDevice* d, uint32_t a, const void* data, uint32_t n) {
    assert(a >= d->ownedBegin && n <= d->ownedEnd - a);
    const uint8_t* p = data;
    ++calls;
    for(uint32_t i = 0; i < n; ++i) {
        assert((Memory[a + i] & p[i]) == p[i]);
    }
    for(uint32_t i = 0; i < n; ++i) {
        if(changed == limit) {
            return FLASH_ENGINE_VERIFY;
        }
        Memory[a + i] &= p[i];
        ++changed;
    }
    return 0;
}

static FlashDevice Device(void) {
    FlashDevice d = {0};
    d.base = 0x400000;
    d.capacity = 0x100000;
    d.ramEnd = 0x40000;
    d.family = FLASH_ENGINE_INTEL;
    d.width = 1;
    d.commandMask = 255;
    d.regionCount = 1;
    d.regions[0] = (FlashRegion){0, 8, 0x20000};
    d.ownedBegin = 0x480000;
    d.ownedEnd = 0x4a0000;
    return d;
}

static AppletLayout Layout(void) {
    return (AppletLayout){0x480000, 0x4c0000, 0x4558, 0x3d800, 0x30000, 0x4c2fee, 0x4c3248};
}

static void Source(unsigned n) {
    memset(Memory, 255, sizeof Memory);
    memset(Memory + 0x1000, 0, 72);
    Put(0x1000, 0x8000);
    Put(0x1004, n / 2);
    Put(0x1008, n);
    Put(0x100c, 0x20000);
    Put(0x1010, 512);
    Put(0x1014, n / 3);
    Put(0x1020, 4);
    memcpy(Memory + 0x1034, "Example", 8);
    Memory[0x1044] = 3;
    Memory[0x1045] = 1;
    Memory[0x1047] = 0x2d;
    for(unsigned i = 0; i < n; ++i) {
        Memory[0x8000 + i] = i ? ((i * 0x9e3779b1u) ^ (i * 0x9e3779b1u >> 13)) >> 16 : 7;
    }
    calls = changed = 0;
    limit = 0xffffffff;
}

/* Interrupt each byte or word of the length and RAM-size fields.
 * The in-flight unit can read as any value, including a valid length. */
static void CheckPrefixCuts(FlashDevice* device, AppletLayout* layout) {
    ArchiveStore store;
    Source(0);
    uint32_t tail = layout->begin;
    for(unsigned width = 1; width <= 2; width++) {
        for(unsigned offset = 4; offset < 12; offset += width) {
            Put(tail + 4, ArchiveRecordSize(129));
            Put(tail + 8, 0);
            memset(Memory + tail + offset, 255, 12 - offset);
            for(unsigned value = 0; value < (1u << (8 * width)); value++) {
                Memory[tail + offset] = value;
                if(width == 2) {
                    Memory[tail + offset + 1] = value >> 8;
                }
                assert(!ArchiveStoreOpen(&store, device, layout, device->ownedEnd));
                assert(!store.records);
                uint32_t expected = Read(tail + 8) != UINT32_MAX ? ArchiveRecordSize(129)
                                    : Read(tail + 4) != UINT32_MAX ? 8 : 0;
                assert(ArchiveStoreOrphanSize(&store) == expected);
            }
        }
    }
    /* A distant payload without a prefix cannot establish ownership. */
    memset(Memory + tail, 255, 12);
    Memory[tail + ARCHIVE_HEADER_BYTES] = 31;
    assert(!ArchiveStoreOpen(&store, device, layout, device->ownedEnd));
    assert(store.dirty && !ArchiveStoreOrphanSize(&store));
}

int main(void) {
    FlashDevice d = Device();
    AppletLayout l = Layout();
    ArchiveStore s;
    ArchiveRecord r;
    CheckPrefixCuts(&d, &l);
    uint8_t gzip[129] = {31, 139, 8};
    for(unsigned cut = 0; cut <= sizeof gzip + 140; cut++) {
        Source(0);
        limit = cut;
        assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
        int result = ArchiveStoreWriteGzip(&s, sizeof gzip, 0, gzip, 128);
        if(!result) {
            result = ArchiveStoreWriteGzip(&s, sizeof gzip, 128, gzip + 128, 1);
        }
        if(!result)
            result =
                ArchiveStorePublishGzip(&s, "Book.gz", sizeof gzip, ArchiveCRC(gzip, sizeof gzip));
        assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
        if(cut < sizeof gzip + 140) {
            assert(result && !s.records && s.dirty == (cut != 0));
            uint32_t expected = cut > 4 ? ArchiveRecordSize(sizeof gzip) : cut ? 8 : 0;
            assert(ArchiveStoreOrphanSize(&s) == expected);
        } else {
            assert(!result && s.records == 1 && ArchiveStoreFind(&s, 0, &r));
            assert(r.codec == ARCHIVE_GZIP && ArchiveRecordVerify(&r));
        }
    }
    puts("PASS USB prefix byte/word faults, payload and publication cuts");
    unsigned n = 1001, total = n + 132 + 4 + 4;
    /* Interrupt after every programmed byte across data, metadata, footer and
     * both signature words. Reopening may expose the complete record only. */
    for(unsigned cut = 0; cut <= total; ++cut) {
        Source(n);
        limit = cut;
        assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
        uint32_t address = 0;
        int32_t result = ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, &address);
        assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
        assert(Read(0x1004) == n / 2 && Read(0x1008) == n && Memory[0x8000] == 7);
        if(cut < total) {
            assert(result && !address && !s.records);
            if(cut) {
                assert(s.dirty);
            } else {
                assert(!s.dirty);
            }
            unsigned before = calls;
            if(s.dirty) {
                assert(ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0) == ARCHIVE_STORE_DIRTY &&
                       calls == before);
            }
        } else {
            assert(!result && address == 0x480000 && s.records == 1 && !s.dirty);
            assert(ArchiveStoreFind(&s, 0, &r) && ArchiveRecordVerify(&r));
            assert(r.group == 3 && r.native.tag == 0x2d && r.native.saved == n &&
                   r.native.length == n / 2);
        }
    }
    Source(512);
    memset(Memory + 0x8000, 'A', 512);
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
    assert(!ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0));
    assert(ArchiveStoreFind(&s, 0, &r) && r.codec == ARCHIVE_DEFLATE && r.stored < 64 &&
           ArchiveRecordVerify(&r));
    unsigned compressedTotal = changed;
    for(unsigned cut = 0; cut <= compressedTotal; ++cut) {
        Source(512);
        memset(Memory + 0x8000, 'A', 512);
        limit = cut;
        assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
        int32_t result = ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0);
        assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
        assert(Read(0x1004) == 256 && Read(0x1008) == 512 && Memory[0x8000] == 'A');
        if(cut < compressedTotal) {
            assert(result && !s.records);
        } else {
            assert(!result && ArchiveStoreFind(&s, 0, &r) && ArchiveRecordVerify(&r));
        }
    }
    Source(0);
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
    assert(!ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0));
    assert(ArchiveStoreFind(&s, 0, &r) && ArchiveRecordVerify(&r));
    assert(!ArchiveStoreDelete(&s, r.address));
    assert(!s.records && s.deleted == 1);
    assert(!ArchiveStoreDelete(&s, r.address));
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd) && !s.records && s.deleted == 1);
    Source(1024);
    Put(0x1008, 0x20001);
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
    assert(ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0) == ARCHIVE_STORE_SOURCE && !calls);
    Source(1024);
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
    s.append = s.limit - 140;
    assert(ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0) == ARCHIVE_STORE_FULL && !calls);
    assert(s.required > 140 && s.required <= 1164);
    /* Non-chain legacy data is not permission to overwrite it. Appends can
     * use the earlier blank gap only while leaving a full FF scanner gate. */
    Source(0);
    Memory[0x480000 + 200] = 0xc0;
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd) && !s.dirty &&
           ArchiveStoreAvailable(&s) == 196);
    assert(!ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0));
    assert(ArchiveStorePackedSpace(&s, l.begin, s.append) == 196);
    assert(ArchiveStorePackedSpace(&s, l.begin + 2, s.append) == 194);
    assert(Read(s.append) == 0xffffffff && Memory[0x480000 + 200] == 0xc0);
    Source(0);
    Memory[0x480000 + 140] = 0xc0;
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd) && s.dirty &&
           ArchiveStoreAvailable(&s) == 136);
    assert(ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0) == ARCHIVE_STORE_DIRTY && !calls);
    Source(0);
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd));
    for(unsigned i = 0; i < 300; ++i) {
        assert(!ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0));
    }
    assert(s.records == 300 && s.nextSerial == 301);
    for(unsigned i = 0; i < 300; ++i) {
        assert(ArchiveStoreFind(&s, i, &r) && r.serial == i + 1);
    }
    assert(ArchiveStoreFind(&s, 249, &r));
    assert(!ArchiveStoreDelete(&s, r.address));
    assert(ArchiveStoreFind(&s, 249, &r) && r.serial == 251);
    assert(!ArchiveStoreOpen(&s, &d, &l, d.ownedEnd) && s.records == 299 && s.deleted == 1);
    assert(ArchiveStoreFind(&s, 298, &r) && r.serial == 300);
    unsigned previousCalls = calls;
    s.readOnly = true;
    assert(ArchiveStoreBackup(&s, 0xa000, 0x1000, 0, 0, 0) == ARCHIVE_STORE_READ_ONLY);
    assert(ArchiveStoreDelete(&s, r.address) == ARCHIVE_STORE_READ_ONLY && calls == previousCalls);
    puts("PASS raw backup byte-cut matrix, unchanged RAM source, dirty-tail refusal, empty/deleted "
         "records, source/space preflight");
}
