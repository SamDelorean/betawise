#include "../UsbFiles.h"
/* Synthetic metadata and allocator peer; no device or saved session access.
 * The responder and native reader are the production C sources. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "os3k.h"
static uint8_t ram[0x40000], flash[0x100000];
static uint32_t folder, nextAddress, budget;
static uint16_t current;
static bool writable, ptp, raw;
static unsigned count;
static uint8_t packetSize = 8;
static uint32_t positions[128];

uint8_t UsbFilesMemoryByte(uint32_t a) {
    if(a < sizeof ram) return ram[a];
    if(a >= 0x400000 && a < 0x500000) return flash[a - 0x400000];
    return 0;
}
static void Put16(uint32_t a, uint16_t n) { ram[a] = n >> 8; ram[a+1] = n; }
static void Put32(uint32_t a, uint32_t n) { Put16(a, n >> 16); Put16(a+2, n); }
static uint32_t Get32(uint32_t a) {
    return (uint32_t)ram[a]<<24 | (uint32_t)ram[a+1]<<16 |
           (uint32_t)ram[a+2]<<8 | ram[a+3];
}
static uint32_t Record(unsigned index) { return 0x1042 + index * 72; }
static void Publish(void) {
    Put32(0xF4A, 0x1042); ram[0xF4E] = count;
    Put32(0x3446, 0x1042 + count*72);
}
uint8_t UsbPacketSize(void) { return packetSize; }
void FixturePacketSize(uint8_t size) { packetSize = size; }
bool UsbIsPtp(void) { return ptp; }
bool UsbWritable(void) { return writable; }
bool UsbRawEnabled(void) { return raw; }
int32_t FileSetFolder(uint32_t a, uint32_t* unused) {
    (void)unused;
    if(a != 1) return -7;
    uint32_t old = folder; folder = a; return old;
}
void FileClose(void) {}
uint32_t FileGetFreeSpace(void) {
    uint32_t free = 0x30000 - nextAddress;
    return free < budget ? free : budget;
}
void FixtureFreeBudget(uint32_t free) { budget = free; }
int32_t FileCreate(uint8_t a, const char* name, uint32_t b, uint32_t length) {
    (void)a;
    if(length < b) length = b;
    if(length < 512) length = 512;
    if(folder != 1 || count >= 100 || length > FileGetFreeSpace()) return -1;
    uint32_t r = Record(count++);
    memset(ram+r, 0, 72);
    Put32(r, nextAddress); Put32(r+12, length);
    nextAddress += length;
    budget -= length;
    positions[count-1] = 0;
    strncpy((char*)ram+r+0x34, name, 15);
    Put16(r+0x44, count); Publish(); return count;
}
int32_t FileWriteBuffer(uint16_t id, const void* bytes, uint32_t n, uint32_t mode) {
    if(folder != 1 || !id || id > count || (mode != 1 && mode != 3)) return -1;
    uint32_t r = Record(id-1), len = Get32(r+4);
    uint32_t offset = mode == 1 ? len : positions[id-1];
    if(n > Get32(r+12)-offset) return -1;
    memcpy(ram+Get32(r)+offset, bytes, n);
    if(offset+n > len) Put32(r+4, offset+n);
    if(mode != 1) positions[id-1] += n;
    return n;
}
int32_t FileTestFlags(uint16_t id, uint32_t mask) {
    if(!id || id > count) return -1;
    return Get32(Record(id-1)+0x20) & mask;
}
int32_t FileDelete(uint16_t id) {
    if(folder != 1 || !id || id > count) return -1;
    uint32_t address = Get32(Record(id-1)), capacity = Get32(Record(id-1)+12);
    memmove(ram+address, ram+address+capacity, nextAddress-address-capacity);
    nextAddress -= capacity;
    budget += capacity;
    for(unsigned i=0; i<count; ++i) {
        uint32_t r = Record(i);
        if(Get32(r) > address) Put32(r,Get32(r)-capacity);
    }
    memmove(ram+Record(id-1), ram+Record(id), (count-id)*72);
    memmove(positions+id-1, positions+id, (count-id)*sizeof *positions);
    --count;
    for(unsigned i=0; i<count; ++i) Put16(Record(i)+0x44, i+1);
    Publish(); return 0;
}

void FixtureArchiveClear(void);
void FixtureInstallClear(void);
void FixtureInit(int isPtp, int isWritable) {
    UsbLayout native = {.applets = {0x408000, 0x4c0000, 0x4558, 0x3d800, 0, 0, 0},
                        .directory = 0xd82, .folders = 0xf42,
                        .codeBegin = 0x4c0000, .codeEnd = 0x500000};
    UsbFilesBind(&native);
    FixtureArchiveClear();
    FixtureInstallClear();
    memset(ram, 0, sizeof ram); memset(flash, 0, sizeof flash);
    folder = 1; count = 0; current = 0; nextAddress = 0x5000; budget = 0x30000-nextAddress;
    ptp = isPtp; writable = isWritable; raw = false;
    flash[0x8000]=0xC0; flash[0x8001]=0xFF;
    flash[0x8002]=0xEE; flash[0x8003]=0xAD;
    flash[0x8014]=0xa1;flash[0x8015]=0xf1;
    memcpy(flash+0x8018, "Fixture", 8); Put32(0xD86, 0x408000);
    Put32(0x354E, 0x30000);
    int32_t id = FileCreate(0, "FIRST.BIN", 0, 9);
    FileWriteBuffer(id, "123456789", 9, 1);
    FileCreate(0, "SECRET.BIN", 0, 0);
    ram[Record(1)+0x18] = 'x';
    id = FileCreate(0, "SPECIAL.BIN", 0, 0);
    Put32(Record(id-1)+0x20, 1);
}
unsigned FixtureCount(void) { return count; }

void FixtureRejectFolder(void) {
    /* A valid installed applet with an empty folder rejected by native -7. */
    memcpy(flash+0x9000, flash+0x8000, 0x94);
    flash[0x9014]=0xe2;flash[0x9015]=0x22;
    memcpy(flash+0x9018, "Empty", 6);
    Put32(0xD8A, 0x409000);
}

void FixtureOwner(uint16_t id, int rawEnabled) {
    flash[0x8014] = id >> 8; flash[0x8015] = id;
    raw = rawEnabled;
}

int32_t FileOpen(uint16_t id, unsigned unused) {
    (void)unused;
    if(id && id <= count) {current=id;return id;}
    return -1;
}
int32_t FileQuerySize(uint16_t id) {
    return id && id <= count ? (int32_t)Get32(Record(id-1)+4) : -1;
}
int32_t FileAccessTag(uint16_t id, uint16_t tag, uint16_t* result) {
    if(!id || id > count) return -1;
    uint32_t a = Record(id-1)+0x46;
    if(result) *result = ((uint16_t)ram[a]<<8) | ram[a+1];
    else {Put16(a, tag);}
    return 0;
}
int32_t TextEditorInit(TextEditor_t* editor, uint16_t id, unsigned flags, uint32_t max,
                       uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    (void)max; (void)x; (void)y; (void)w; (void)h;
    if(!id || id > count) return -1;
    uint32_t r = Record(id-1);
    if(flags && !(Get32(r+0x20)&4)) return -1;
    editor->file_id = id; editor->read_only = flags & TEXT_EDITOR_READ_ONLY;
    if(!flags) Put32(r+0x20, Get32(r+0x20)|4);
    return 0;
}
int32_t TextScanInit(TextEditor_t* editor, TextScan_t* scan, unsigned unused) {
    (void)unused;
    scan->editor = editor; scan->offset = scan->flags = 0; return 0;
}
uint32_t TextScanRead(TextScan_t* scan, uint32_t maximum, uint8_t* output,
                      bool reverse, unsigned mode, bool hidden, bool protected,
                      bool forms, bool sensitive, const char* needle) {
    (void)reverse; (void)mode; (void)protected; (void)forms; (void)sensitive; (void)needle;
    uint32_t r = Record(scan->editor->file_id-1), length = Get32(r+4), n = 0;
    const uint8_t* data = ram+Get32(r);
    while(scan->offset < length && n < maximum) {
        uint8_t c = data[scan->offset++];
        if(c == 0xB1 || c == 0xB2) {
            uint8_t mask = data[scan->offset];
            if(c == 0xB1) scan->flags |= mask; else scan->flags &= ~mask;
            scan->offset += 2; continue;
        }
        if(c == 0xBF) { scan->offset += data[scan->offset]-1; continue; }
        if(c == 0xA7 || c == 0x8F) continue;
        if(c == 0xB0) { c = data[scan->offset]; scan->offset += 2; }
        if(hidden && (scan->flags&1)) continue;
        if(c == 0x81) c = ' ';
        output[n++] = c;
    }
    return n;
}
int32_t TextScanInsert(TextScan_t* scan, void* data, uint32_t count, unsigned mode) {
    (void)mode;
    if(scan->editor->read_only) return -1;
    for(uint32_t i=0; i<count; ++i) {
        uint8_t c = ((uint8_t*)data)[i], bytes[3] = {0xB0, c, 0xB0};
        bool quote = c == 0x8F || (c >= 0xA1 && c <= 0xBF);
        uint32_t n = quote ? 3 : 1;
        if(FileWriteBuffer(scan->editor->file_id, quote ? bytes : &c, n, 1) != (int32_t)n)
            return -1;
    }
    return 0;
}
int32_t TextEditorSavePosition(TextEditor_t* unused) { (void)unused; return 0; }

void FixtureEncoded(const uint8_t* bytes, uint32_t length) {
    uint32_t r = Record(0), address = Get32(r);
    memcpy(ram+address, bytes, length);
    Put32(r+4, length); Put32(r+0x20, 4);
    if(nextAddress < address+length) nextAddress = address+length;
}

uint32_t AppletFindById(uint16_t id) { return id==0xa1f1 ? 1 : 0; }
int32_t FileSeek(uint16_t id, int32_t offset, unsigned origin) {
    if(folder!=1 || !id || id>count || origin || offset<0 || (uint32_t)offset>Get32(Record(id-1)+4)) return -1;
    positions[id-1]=offset;return offset;
}
int32_t FileReadBuffer(uint16_t id, void* out, uint32_t n) {
    if(folder!=1 || !id || id>count) return -1;
    uint32_t r=Record(id-1), left=Get32(r+4)-positions[id-1];
    if(n>left)n=left;
    memcpy(out,ram+Get32(r)+positions[id-1],n);positions[id-1]+=n;return n;
}
char* FileAccessName(uint16_t id, char* name, uint8_t rename) {
    if(folder!=1 || !id || id>count) return 0;
    char* stored=(char*)ram+Record(id-1)+0x34;
    if(rename) {strncpy(stored,name,15);stored[15]=0;}
    else {memcpy(name,stored,16);name[15]=0;}
    return name;
}
int32_t FileAccessPassword(uint16_t id, char* password, uint8_t read) {
    if(folder!=1 || !id || id>count) return -1;
    char* stored=(char*)ram+Record(id-1)+0x18;
    if(read) {memcpy(password,stored,6);password[6]=0;}
    else {memset(stored,0,6);memcpy(stored,password,strlen(password)>6?6:strlen(password));}
    return 0;
}

unsigned FixtureNamed(const char* name) {
    for(unsigned i=0; i<count; ++i)
        if(!strcmp((char*)ram+Record(i)+0x34,name)) return i+1;
    return 0;
}
int32_t FileSetCurrentLength(int32_t length) {
    if(length == FILE_LENGTH_SNAPSHOT_ALL) {
        return 0;
    }
    if(!current || current>count || length<0 || (uint32_t)length>Get32(Record(current-1)+12)) return -1;
    Put32(Record(current-1)+4,length); return length;
}
void* FileBindState(uint16_t id, void** data, uint32_t* length, uint32_t* capacity, uint32_t* position) {
    if(!id || id>count) return NULL;
    uint32_t r=Record(id-1);
    if(data)*data=ram+Get32(r);
    if(length)*length=Get32(r+4);
    if(capacity)*capacity=Get32(r+12);
    if(position)*position=positions[id-1];
    return ram+Get32(r);
}
int32_t FileUpdateFlags(uint16_t id, uint32_t mask, uint8_t set) {
    if(!id || id>count)return -1;
    uint32_t r=Record(id-1)+32, flags=Get32(r);
    Put32(r,set==1?flags|mask:flags&~mask);return id;
}

uint32_t FileGetUnusedCapacity(uint16_t id) {
    return id && id<=count ? Get32(Record(id-1)+12)-Get32(Record(id-1)+4) : 0;
}

/* Read-only archive fixture. The actual archive walker/record/codec reader is
 * linked; only firmware discovery is replaced by explicit synthetic bounds. */
#include "../ArchiveService.h"
static bool archiveEnabled;

void FixtureArchiveClear(void) {
    archiveEnabled = false;
}

void FixtureArchiveBytes(uint32_t address, const uint8_t* bytes, uint32_t count) {
    if(!archiveEnabled) {
        memset(flash + 0x50000, 255, 0x30000);
    }
    archiveEnabled = true;
    if(address >= 0x450000 && address <= 0x480000 && count <= 0x480000 - address) {
        memcpy(flash + address - 0x400000, bytes, count);
    }
}

int32_t ArchiveServiceRead(ArchiveService* service) {
    memset(service, 0, sizeof *service);
    if(!archiveEnabled) {
        return -60;
    }
    service->store.layout = (AppletLayout){0x450000, 0x480000, 0x4558, 0x3d800, 0x392a8, 0, 1};
    service->store.limit = 0x480000;
    service->store.readOnly = true;
    return 0;
}

static uint32_t Flash32(uint32_t address) {
    uint32_t v = 0;
    for(unsigned i = 0; i < 4; ++i) {
        v = v << 8 | UsbFilesMemoryByte(address + i);
    }
    return v;
}

bool AppletWalkValidate(uint32_t routine, uint32_t address, uint32_t ram) {
    (void)routine;
    uint32_t size = Flash32(address + 4);
    return Flash32(address) == 0xc0ffeead && size >= 140 && !(size & 1) &&
           size <= 0x480000 - address && Flash32(address + 8) <= ram &&
           Flash32(address + 132) != 0 &&
           (Flash32(address + size - 4) == 0xcafefeed || Flash32(address + size - 6) == 0xcafefeed);
}

#include "../Compaction.h"
#include "../AppletInstall.h"
#include <stdlib.h>
#include <assert.h>
static bool installFixture;
static uint32_t installWrites, intents;
static bool installFault;

void FixtureInstallFault(void) {
    installFault = true;
}

static uint32_t planShadow[16384];
static bool published;

static void FlashPut32(uint32_t a, uint32_t v) {
    for(unsigned i = 0; i < 4; ++i) {
        flash[a - 0x400000 + i] = v >> (24 - i * 8);
    }
}

void FixtureInstallClear(void) {
    installFixture = published = installFault = false;
    installWrites = intents = 0;
}

void FixtureInstallInit(void) {
    FixtureInit(0, true);
    installFixture = true;
    memset(flash + 0x8000, 255, 0xb8000);
    memset(flash + 0x8000, 0, 136);
    FlashPut32(0x408000, 0xc0ffeead);
    FlashPut32(0x408004, 4096);
    FlashPut32(0x408008, 256);
    FlashPut32(0x408010, 0xff000040);
    flash[0x8014] = 0xa1;
    flash[0x8015] = 0xf1;
    flash[0x8016] = 1;
    memcpy(flash + 0x8018, "FileManager", 12);
    FlashPut32(0x408084, 148);
    FlashPut32(0x408ffc, 0xcafefeed);
    Put16(0x3556, 0xa000);
    Put32(0x354e, 0x3d700);
    Put32(0x3446, Record(count - 1));
}

int32_t ArchiveServiceInspect(ArchiveService* s) {
    memset(s, 0, sizeof *s);
    if(!installFixture) {
        return ARCHIVE_SETUP_NEEDED;
    }
    FlashDevice* d = &s->identity.device;
    d->base = 0x400000;
    d->capacity = 0x100000;
    d->ownedBegin = 0x408000;
    d->ownedEnd = 0x4c0000;
    d->ramEnd = 0x40000;
    d->family = FLASH_ENGINE_INTEL;
    d->width = 1;
    d->commandMask = 255;
    d->regionCount = 4;
    d->regions[0] = (FlashRegion){0, 1, 0x4000};
    d->regions[1] = (FlashRegion){0x4000, 2, 0x2000};
    d->regions[2] = (FlashRegion){0x8000, 1, 0x18000};
    d->regions[3] = (FlashRegion){0x20000, 7, 0x20000};
    s->workspace = (BootstrapWorkspace){0x460000, 0x480000, 0x4a0000, 0x4c0000, 0x20000};
    s->firmware.applets = (AppletLayout){0x408000, 0x4c0000, 0x4558, 0x3d800, 0x392a8, 0, 1};
    s->firmware.directory = 0xd82;
    s->firmware.ramIds = 0xe02;
    s->firmware.ramStartup = 0x3556;
    FlashDevice pool = *d;
    pool.ownedEnd = 0x460000;
    return ArchiveStoreOpen(&s->store, &pool, &s->firmware.applets, 0x460000);
}

int32_t AppletInstallHostProgram(const FlashDevice* d, uint32_t a, const void* bytes, uint32_t n,
                                 uint32_t polls, uint32_t* completed) {
    (void)polls;
    const uint8_t* data = bytes;
    *completed = 0;
    assert(!FlashEngineValidate(d) && a >= d->ownedBegin && n <= d->ownedEnd - a);
    for(unsigned i = 0; i < n; ++i) {
        assert((flash[a - 0x400000 + i] & data[i]) == data[i]);
    }
    for(unsigned i = 0; i < n; ++i) {
        flash[a - 0x400000 + i] &= data[i];
    }
    *completed = n;
    ++installWrites;
    if(installFault) {
        installFault = false;
        return FLASH_ENGINE_VERIFY;
    }
    return 0;
}

int32_t ArchiveStoreHostProgram(const FlashDevice* d, uint32_t a, const void* p, uint32_t n) {
    uint32_t done;
    return AppletInstallHostProgram(d, a, p, n, 0, &done);
}

int32_t FlashEngineHostRun(FlashCommand* c) {
    (void)c;
    return FLASH_ENGINE_DEVICE;
}

uint32_t FixtureInstallWrites(void) {
    return installWrites;
}

uint32_t FixtureInstallIntents(void) {
    return intents;
}

int32_t ArchiveJournalIntentKind(ArchiveService* s, uint32_t a, uint32_t n, uint32_t header,
                                 uint32_t checksum, uint16_t kind, uint16_t owner,
                                 ArchiveProgress progress, void* context) {
    (void)s;
    (void)header;
    (void)checksum;
    (void)progress;
    (void)context;
    assert(a >= 0x409000 && a < 0x460000 && n >= 154 && kind == ARCHIVE_APPLET_KIND && owner);
    ++intents;
    return 0;
}

int32_t ArchiveJournalCurrent(const ArchiveService* s, const RecoveryImage** image) {
    (void)s;
    *image = published ? (const RecoveryImage*)planShadow : NULL;
    return 0;
}

const RecoveryExtra* ArchiveJournalExtra(const RecoveryImage* p) {
    return p ? (const RecoveryExtra*)((const uint8_t*)p + p->catalogOffset +
                                      p->catalogCount * sizeof(RecoveryCatalog))
             : NULL;
}

void ArchiveJournalBase(const ArchiveService* s, RecoveryImage* p, RecoveryExtra* e) {
    memset(p, 0, sizeof *p);
    memset(e, 0, sizeof *e);
    p->magic = RECOVERY_MAGIC;
    p->commit = RECOVERY_COMMIT;
    p->done = p->handoff = 0xffffffff;
    p->base = s->identity.device.base;
    p->capacity = s->identity.device.capacity;
    p->ramEnd = 0x40000;
    p->ownedBegin = 0x408000;
    p->ownedEnd = 0x4c0000;
    p->bank0 = 0x460000;
    p->bank1 = 0x480000;
    p->bankSize = 0x20000;
    p->scratch = 0x4a0000;
    p->scratchEnd = 0x4c0000;
    p->capsuleLength = 2;
    p->stepOffset = sizeof *p;
    p->managerId = 0xa1f1;
    p->previousStartup = 0xa000;
    p->planVersion = 1;
    p->ramStartup = 0x3556;
    e->magic = RECOVERY_EXTRA_MAGIC;
    e->metadataEnd = 0x4558;
    e->originalStartup = 0xa000;
}

bool ArchiveJournalWords(const void* words, uint32_t bytes, JournalSink sink, void* context) {
    const uint32_t* p = words;
    assert(!(bytes & 3));
    while(bytes) {
        uint32_t value = *p++;
        for(unsigned i = 0; i < 4; ++i) {
            if(!sink(context, value >> (24 - i * 8))) {
                return false;
            }
        }
        bytes -= 4;
    }
    return true;
}

bool CompactionMirrors(ArchiveService* s, uint32_t metadataEnd, JournalSink sink, void* context,
                       uint32_t* count) {
    (void)s;
    (void)metadataEnd;
    (void)sink;
    (void)context;
    *count = 0;
    return true;
}

static uint32_t emitOffset;

static bool PlanByte(void* context, uint8_t b) {
    (void)context;
    assert(emitOffset < 65536);
    flash[0x80088 + emitOffset++] = b;
    return true;
}

int32_t ArchiveJournalPublish(ArchiveService* s, RecoveryImage* p, JournalEmit emit, void* context,
                              ArchiveProgress progress, void* progressContext) {
    (void)s;
    (void)progress;
    (void)progressContext;
    assert(!published);
    p->generation = 1;
    emitOffset = 0;
    assert(emit(context, p, PlanByte, NULL) && emitOffset == p->bytes);
    for(unsigned i = 0; i < p->bytes / 4; ++i) {
        planShadow[i] = Flash32(0x480088 + i * 4);
    }
    published = true;
    return 0;
}

int32_t CompactionFinish(ArchiveService* s, const RecoveryImage* p) {
    (void)s;
    RecoveryImage* image = (RecoveryImage*)p;
    const RecoveryExtra* e = ArchiveJournalExtra(p);
    Put16(p->ramStartup, e->originalStartup);
    image->handoff = RECOVERY_RETIRING;
    return 0;
}

void CompactionStart(const ArchiveService* s) {
    (void)s;
    abort();
}

uint8_t FixtureFlashByte(uint32_t a) {
    assert(a >= 0x400000 && a < 0x500000);
    return flash[a - 0x400000];
}

uint32_t FixturePlanWord(uint32_t i) {
    assert(published && i < 16384);
    return planShadow[i];
}

void FixtureApplyInstall(void) {
    assert(published);
    RecoveryImage* p = (RecoveryImage*)planShadow;
    const RecoveryStep* steps = (const RecoveryStep*)((const uint8_t*)p + p->stepOffset);
    const RecoveryPart* parts = (const RecoveryPart*)((const uint8_t*)p + p->partOffset);
    uint8_t temp[0x20000];
    for(unsigned i = 0; i < p->stepCount; ++i) {
        const RecoveryStep* step = &steps[i];
        assert(step->length <= sizeof temp);
        memset(temp, 255, step->length);
        for(unsigned k = 0; k < step->count; ++k) {
            const RecoveryPart* part = &parts[step->first + k];
            assert(part->offset + part->length <= step->length);
            for(unsigned n = 0; n < part->length; ++n) {
                temp[part->offset + n] = UsbFilesMemoryByte(part->source + n);
            }
        }
        assert(ArchiveCRC(temp, step->length) == step->checksum);
        memcpy(flash + step->target - 0x400000, temp, step->length);
    }
    const RecoveryCatalog* catalog = (const RecoveryCatalog*)((const uint8_t*)p + p->catalogOffset);
    for(unsigned i = 1; i < 32; ++i) {
        Put32(0xd82 + i * 4, i <= p->catalogCount ? catalog[i - 1].address : 0);
    }
    Put16(0x3556, 0xa1f1);
    p->done = 0;
    p->handoff = RECOVERY_ACK;
}

void FixtureInstallAccess(int p, int w) {
    ptp = p;
    writable = w;
}

/* Fault/admission inputs are deliberately outside the production interface. */
void FixtureInstallBytes(uint32_t a, const uint8_t* bytes, uint32_t n) {
    assert(a >= 0x400000 && n <= 0x500000 - a);
    memcpy(flash + a - 0x400000, bytes, n);
}

void FixtureInstallSlots(unsigned n) {
    assert(n >= 1 && n <= 31);
    for(unsigned i = 1; i < n; ++i) {
        uint32_t a = 0x408000 + i * 4096;
        memcpy(flash + a - 0x400000, flash + 0x8000, 4096);
        flash[a - 0x400000 + 20] = 0xe0;
        flash[a - 0x400000 + 21] = i;
        Put32(0xd82 + (i + 1) * 4, a);
    }
}
