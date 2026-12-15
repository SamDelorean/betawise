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
void FixtureInit(int isPtp, int isWritable) {
    FixtureArchiveClear();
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
