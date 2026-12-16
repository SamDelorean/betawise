#include "AppletInstall.h"
#include "Compaction.h"
#include "UsbFiles.h"
#include "os3k.h"
#ifdef APPLET_INSTALL_HOST
extern int32_t AppletInstallHostProgram(const FlashDevice*, uint32_t, const void*, uint32_t,
                                        uint32_t, uint32_t*);
#define FlashEngineProgram AppletInstallHostProgram
#endif

/* Only the scanner prefix is buffered. The callback offset field starts at 0x84.
 * Publish the signature and retire the old flags through the recovery plan. */
enum { SCANNER_PREFIX_BYTES = 136, APPLET_FLAGS_OFFSET = 16, APPLET_CALLBACK_OFFSET = 132 };

#define NATIVE_APPLET_MAGIC 0xc0ffeeadu
#define REMOVED_FLAGS_WORD 0xfeffffffu

static ArchiveService g_installService;
static bool g_enabled, g_receiving, g_pending, g_needsCompaction;
static uint32_t g_expectedBytes, g_receivedBytes, g_destination, g_inputCrc, g_previousHeader;
static uint8_t g_header[SCANNER_PREFIX_BYTES] __attribute__((aligned(2)));
static uint16_t g_appletId;
static int32_t g_lastError;

/* FMI1 marks compatible self-upgrades. It does not authenticate an image. */
static const uint8_t g_upgradeContract[16] = {0x46, 0x4d, 0x49, 0x31, 0x5e, 0xc3, 0x71, 0xa9,
                                              0x27, 0xd4, 0x62, 0x0b, 0x8f, 0xb5, 0x3a, 0x90};

static uint32_t ReadHeader32(const uint8_t* bytes) {
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | bytes[3];
}

static uint16_t ReadHeader16(const uint8_t* bytes) {
    return (uint16_t)bytes[0] << 8 | bytes[1];
}

static uint32_t Read32(uint32_t address) {
    uint32_t value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        value = value << 8 | UsbFilesMemoryByte(address + i);
    }
    return value;
}

static uint16_t Read16(uint32_t address) {
    return (uint16_t)UsbFilesMemoryByte(address) << 8 | UsbFilesMemoryByte(address + 1);
}

void AppletInstallForget(void) {
    g_lastError = 0;
    g_enabled = g_receiving = g_pending = g_needsCompaction = false;
    g_expectedBytes = g_receivedBytes = g_destination = g_previousHeader = g_appletId = 0;
}

void AppletInstallAbort(void) {
    if(g_enabled && !g_pending && g_installService.store.dirty) {
        g_needsCompaction = true;
    }
    g_receiving = false;
    g_receivedBytes = 0;
}

bool AppletInstallEnabled(void) {
    return g_enabled;
}

bool AppletInstallPending(void) {
    return g_pending;
}

int32_t AppletInstallLastError(void) {
    return g_lastError;
}

bool AppletInstallProgress(uint32_t* done, uint32_t* total) {
    if(!g_enabled || !g_receiving) {
        return false;
    }
    *done = g_receivedBytes;
    *total = g_expectedBytes;
    return true;
}

bool AppletInstallNeedsCompact(void) {
    return g_needsCompaction;
}

int32_t AppletInstallEnable(bool enable) {
    if(g_pending) {
        return APPLET_INSTALL_BUSY;
    }
    g_receiving = false;
    g_enabled = false;
    g_needsCompaction = false;
    g_lastError = 0;
    if(!enable) {
        return 0;
    }
    if(ArchiveCRC(g_upgradeContract, sizeof g_upgradeContract) != 0x13f6fca1u) {
        return APPLET_INSTALL_INVALID;
    }
    int32_t status = ArchiveServiceInspect(&g_installService);
    if(status) {
        return status;
    }
    g_enabled = true;
    return 0;
}

static bool IsPrivateId(uint16_t id) {
    return id >= 0xf100 && id <= 0xf1ff;
}

static bool ReadLiveCatalog(RecoveryCatalog* catalog, uint32_t* count) {
    *count = 0;
    bool hole = false;
    for(unsigned i = 1; i < 32; ++i) {
        uint32_t headerAddress = Read32(g_installService.firmware.directory + i * 4);
        if(!headerAddress) {
            hole = true;
            continue;
        }
        if(hole || (headerAddress & 1) || headerAddress < g_installService.store.layout.begin ||
           headerAddress > g_installService.store.limit - SCANNER_PREFIX_BYTES ||
           Read32(headerAddress) != NATIVE_APPLET_MAGIC) {
            return false;
        }
        RecoveryCatalog entry = {headerAddress, Read16(headerAddress + 20),
                                 Read32(headerAddress + 8),
                                 Read32(headerAddress + APPLET_FLAGS_OFFSET)};
        if(!entry.id || IsPrivateId(entry.id) || (entry.flags >> 24) != 255) {
            return false;
        }
        for(unsigned j = 0; j < *count; ++j) {
            if(catalog[j].id == entry.id || catalog[j].address == headerAddress) {
                return false;
            }
        }
        catalog[(*count)++] = entry;
    }
    uint32_t mapped = 0;
    AppletWalkState walk;
    AppletWalkEntry item;
    AppletWalkBegin(&g_installService.store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&g_installService.store.layout, &walk, &item)) {
        if(item.live) {
            bool found = false;
            for(unsigned i = 0; i < *count; ++i) {
                if(catalog[i].address == item.address && catalog[i].id == item.id) {
                    mapped |= 1u << i;
                    found = true;
                    break;
                }
            }
            if(!found) {
                return false;
            }
        }
    }
    return walk.stop != APPLET_WALK_UNSAFE && mapped == ((1u << *count) - 1);
}

uint32_t AppletInstallCount(void) {
    if(!g_enabled) {
        return 0;
    }
    AppletWalkState walk;
    AppletWalkEntry item;
    uint32_t count = g_pending ? 1 : 0;
    AppletWalkBegin(&g_installService.store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&g_installService.store.layout, &walk, &item)) {
        if(item.live && !IsPrivateId(item.id) && (!g_pending || item.address != g_previousHeader)) {
            ++count;
        }
    }
    return count;
}

uint32_t AppletInstallHandle(uint32_t ordinal) {
    if(!g_enabled) {
        return 0;
    }
    AppletWalkState walk;
    AppletWalkEntry item;
    AppletWalkBegin(&g_installService.store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&g_installService.store.layout, &walk, &item)) {
        if(item.live && !IsPrivateId(item.id) && (!g_pending || item.address != g_previousHeader) &&
           !ordinal--) {
            return APPLET_USB_HANDLE | item.address;
        }
    }
    return g_pending && !ordinal ? APPLET_USB_HANDLE | g_destination : 0;
}

static void FormatObjectName(AppletObject* object) {
    const char* hex = "0123456789ABCDEF";
    for(unsigned i = 0; i < 4; ++i) {
        object->name[i] = hex[(object->id >> (12 - i * 4)) & 15];
    }
    object->name[4] = '-';
    unsigned nameLength = 5;
    for(unsigned i = 0; i < 36; ++i) {
        uint8_t character = UsbFilesMemoryByte(object->address + 24 + i);
        if(!character) {
            break;
        }
        object->name[nameLength++] =
            character < 32 || character > 126 || character == '/' || character == '\\' ||
                    character == ':' || character == '*' || character == '?' || character == '"' ||
                    character == '<' || character == '>' || character == '|'
                ? '_'
                : character;
    }
    const char* suffix = ".OS3KApp";
    while(*suffix) {
        object->name[nameLength++] = *suffix++;
    }
    object->name[nameLength] = 0;
}

bool AppletInstallObject(uint32_t handle, AppletObject* object) {
    if(!g_enabled || !object || !(handle & APPLET_USB_HANDLE) || handle & 0x80000000) {
        return false;
    }
    uint32_t address = handle & ~APPLET_USB_HANDLE;
    if(g_pending && address == g_destination) {
        *object = (AppletObject){.address = address,
                                 .size = g_expectedBytes,
                                 .ram = ReadHeader32(g_header + 8),
                                 .id = g_appletId};
        FormatObjectName(object);
        return true;
    }
    AppletWalkState walk;
    AppletWalkEntry item;
    AppletWalkBegin(&g_installService.store.layout, APPLET_WALK_TAIL, &walk);
    while(AppletWalkNext(&g_installService.store.layout, &walk, &item)) {
        if(item.address > address) {
            break;
        }
        if(item.address == address && item.live && !IsPrivateId(item.id) &&
           (!g_pending || item.address != g_previousHeader)) {
            *object = (AppletObject){
                .address = address, .size = item.size, .ram = item.ram, .id = item.id};
            FormatObjectName(object);
            return true;
        }
    }
    return false;
}

uint8_t AppletInstallByte(uint32_t address, uint32_t offset) {
    return g_pending && address == g_destination && offset < 4
               ? g_header[offset]
               : UsbFilesMemoryByte(address + offset);
}

uint32_t AppletInstallCapacity(void) {
    return g_enabled ? g_installService.store.limit - g_installService.store.layout.begin : 0;
}

uint32_t AppletInstallAvailable(void) {
    return g_enabled && !g_receiving && !g_pending && !g_installService.store.dirty
               ? ArchiveStoreAvailable(&g_installService.store)
               : 0;
}

int32_t AppletInstallBegin(uint32_t size, uint32_t* handle) {
    if(!g_enabled || !handle || size < 154 || size & 1) {
        return APPLET_INSTALL_INVALID;
    }
    if(g_pending || g_receiving) {
        return APPLET_INSTALL_BUSY;
    }
    int32_t status = ArchiveServiceInspect(&g_installService);
    if(status) {
        return status;
    }
    if(g_installService.store.dirty || size > ArchiveStoreAvailable(&g_installService.store)) {
        g_needsCompaction = true;
        return g_installService.store.dirty ? ARCHIVE_STORE_DIRTY : ARCHIVE_STORE_FULL;
    }
    g_lastError = 0;
    g_destination = g_installService.store.append;
    g_expectedBytes = size;
    g_receivedBytes = 0;
    g_previousHeader = 0;
    g_appletId = 0;
    g_inputCrc = 0xffffffff;
    g_receiving = true;
    *handle = g_destination | APPLET_USB_HANDLE;
    return 0;
}

static bool HasRoomForAppletRam(uint32_t ram, uint32_t oldRam) {
    uint32_t used, limit, slot;
    return UsbFilesRamTail(&used, &limit, &slot) &&
           (ram <= oldRam || (ram - oldRam <= limit - used && ram - oldRam <= FileGetFreeSpace()));
}

static int32_t ValidateHeader(void) {
    uint32_t ram = ReadHeader32(g_header + 8), resource = ReadHeader32(g_header + 12),
             callback = ReadHeader32(g_header + APPLET_CALLBACK_OFFSET);
    g_appletId = ReadHeader16(g_header + 20);
    if(ReadHeader32(g_header) != NATIVE_APPLET_MAGIC ||
       ReadHeader32(g_header + 4) != g_expectedBytes || (g_header[16] != 255) || !g_appletId ||
       IsPrivateId(g_appletId) || g_header[22] != 1 || g_header[23] ||
       ReadHeader32(g_header + 128) || (ram & 1) || callback < SCANNER_PREFIX_BYTES ||
       callback & 1 || callback > g_expectedBytes - 6 ||
       (resource &&
        ((resource & 1) || resource < SCANNER_PREFIX_BYTES || resource >= g_expectedBytes - 4))) {
        return APPLET_INSTALL_INVALID;
    }
    RecoveryCatalog catalog[31];
    uint32_t count;
    if(!ReadLiveCatalog(catalog, &count)) {
        return ARCHIVE_STORE_CORRUPT;
    }
    uint32_t oldRam = 0;
    for(unsigned i = 0; i < count; ++i) {
        if(catalog[i].id == g_appletId) {
            g_previousHeader = catalog[i].address;
            oldRam = catalog[i].ram;
        }
    }
    if(!g_previousHeader && count == 31) {
        return APPLET_INSTALL_SLOTS;
    }
    FileClose();
    if(ram > g_installService.store.layout.ramBudget ||
       (ram > oldRam && ram - oldRam > FileGetFreeSpace())) {
        return APPLET_INSTALL_RAM;
    }
    return ArchiveJournalIntentKind(&g_installService, g_destination, g_expectedBytes,
                                    ArchiveCRC(g_header, sizeof g_header), 0, ARCHIVE_APPLET_KIND,
                                    g_appletId, NULL, NULL);
}

static int32_t ProgramUploadBytes(uint32_t address, const uint8_t* bytes, uint32_t count) {
    FlashDevice device = g_installService.identity.device;
    device.ownedBegin = g_destination;
    device.ownedEnd = g_destination + g_expectedBytes;
    uint32_t completed = 0;
    int32_t status = FlashEngineProgram(&device, address, bytes, count, 16000000, &completed);
    return completed == count && (!status || status == FLASH_ENGINE_LATE) ? 0
           : status                                                       ? status
                                                                          : FLASH_ENGINE_VERIFY;
}

static int32_t FailUpload(int32_t status) {
    g_lastError = status;
    g_receiving = false;
    return status;
}

int32_t AppletInstallWrite(const uint8_t* bytes, uint32_t count) {
    if(!g_receiving || !bytes || count > g_expectedBytes - g_receivedBytes) {
        return FailUpload(APPLET_INSTALL_INVALID);
    }
    for(uint32_t i = 0; i < count; ++i) {
        g_inputCrc = ArchiveCRCByte(g_inputCrc, bytes[i]);
    }
    while(count && g_receivedBytes < sizeof g_header) {
        g_header[g_receivedBytes++] = *bytes++;
        --count;
        if(g_receivedBytes == sizeof g_header) {
            int32_t status = ValidateHeader();
            if(status) {
                return FailUpload(status);
            }
            g_installService.store.dirty = true;
            status = ProgramUploadBytes(g_destination + 4, g_header + 4, sizeof g_header - 4);
            if(status) {
                return FailUpload(status);
            }
        }
    }
    if(count) {
        int32_t status = ProgramUploadBytes(g_destination + g_receivedBytes, bytes, count);
        if(status) {
            return FailUpload(status);
        }
        g_receivedBytes += count;
    }
    return 0;
}

typedef struct {
    RecoveryImage image;
    RecoveryExtra extra;
    RecoveryCatalog catalog[31];
    RecoveryStep steps[3];
    RecoveryPart parts[9];
    uint32_t bank, literalOffset, literals[2];
} Activation;

static uint8_t DesiredByte(uint32_t address) {
    if(address >= g_destination && address < g_destination + 4) {
        return g_header[address - g_destination];
    }
    if(g_previousHeader && address == g_previousHeader + APPLET_FLAGS_OFFSET) {
        return 0xfe;
    }
    return UsbFilesMemoryByte(address);
}

static bool AddTarget(Activation* activation, uint32_t address) {
    FlashSector sector;
    if(FlashEngineSector(&g_installService.identity.device, address, &sector) ||
       sector.begin < g_installService.store.layout.begin ||
       sector.end > g_installService.store.limit) {
        return false;
    }
    for(unsigned i = 0; i < activation->image.stepCount; ++i) {
        if(activation->steps[i].target == sector.begin) {
            return true;
        }
    }
    if(activation->image.stepCount == 3) {
        return false;
    }
    unsigned i = activation->image.stepCount++;
    while(i && activation->steps[i - 1].target > sector.begin) {
        activation->steps[i] = activation->steps[i - 1];
        --i;
    }
    activation->steps[i] = (RecoveryStep){.target = sector.begin,
                                          .length = sector.end - sector.begin,
                                          .prepared = 0xffffffff,
                                          .applied = 0xffffffff};
    return true;
}

static bool AddPart(Activation* activation, uint32_t source, uint32_t offset, uint32_t length) {
    if(!length) {
        return true;
    }
    if(activation->image.partCount == 9) {
        return false;
    }
    activation->parts[activation->image.partCount++] = (RecoveryPart){source, offset, length};
    return true;
}

static bool EmitInstallPlan(void* context, const RecoveryImage* image, JournalSink sink,
                            void* output) {
    Activation* activation = context;
    uint32_t count;
    return ArchiveJournalWords(image, sizeof *image, sink, output) &&
           ArchiveJournalWords(activation->steps, image->stepCount * sizeof(RecoveryStep), sink,
                               output) &&
           ArchiveJournalWords(activation->parts, image->partCount * sizeof(RecoveryPart), sink,
                               output) &&
           ArchiveJournalWords(activation->catalog, image->catalogCount * sizeof(RecoveryCatalog),
                               sink, output) &&
           ArchiveJournalWords(&activation->extra, sizeof activation->extra, sink, output) &&
           CompactionMirrors(&g_installService, activation->extra.metadataEnd, sink, output,
                             &count) &&
           count == activation->extra.mirrorCount &&
           ArchiveJournalWords(activation->literals, sizeof activation->literals, sink, output);
}

static __attribute__((noinline)) int32_t PublishInstallPlan(void) {
    Activation activation = {0};
    ArchiveJournalBase(&g_installService, &activation.image, &activation.extra);
    const RecoveryImage* old;
    int32_t status = ArchiveJournalCurrent(&g_installService, &old);
    if(status) {
        return status;
    }
    activation.bank = old && (uintptr_t)old == g_installService.workspace.bank1 + 0x88
                          ? g_installService.workspace.bank0
                          : g_installService.workspace.bank1;
    if(!ReadLiveCatalog(activation.catalog, &activation.image.catalogCount)) {
        return ARCHIVE_STORE_CORRUPT;
    }
    unsigned slot = activation.image.catalogCount;
    for(unsigned i = 0; i < activation.image.catalogCount; ++i) {
        if(activation.catalog[i].id == g_appletId) {
            slot = i;
            break;
        }
    }
    if(slot == activation.image.catalogCount) {
        if(slot == 31) {
            return APPLET_INSTALL_SLOTS;
        }
        ++activation.image.catalogCount;
    }
    activation.catalog[slot] =
        (RecoveryCatalog){g_destination, g_appletId, ReadHeader32(g_header + 8),
                          ReadHeader32(g_header + APPLET_FLAGS_OFFSET)};
    if(!AddTarget(&activation, g_destination) || !AddTarget(&activation, g_destination + 3) ||
       (g_previousHeader && !AddTarget(&activation, g_previousHeader + APPLET_FLAGS_OFFSET))) {
        return APPLET_INSTALL_INVALID;
    }
    activation.image.partOffset =
        activation.image.stepOffset + activation.image.stepCount * sizeof(RecoveryStep);
    /* Count parts first; source addresses for literals are filled below. */
    for(unsigned i = 0; i < activation.image.stepCount; ++i) {
        RecoveryStep* step = &activation.steps[i];
        step->first = activation.image.partCount;
        uint32_t cursor = step->target, end = cursor + step->length, crc = 0xffffffff;
        for(uint32_t byteAddress = cursor; byteAddress < end; ++byteAddress) {
            crc = ArchiveCRCByte(crc, DesiredByte(byteAddress));
        }
        step->checksum = ~crc;
        while(cursor < end) {
            uint32_t partLength = end - cursor, source = cursor;
            if(cursor >= g_destination && cursor < g_destination + 4) {
                partLength = g_destination + 4 - cursor;
                if(partLength > end - cursor) {
                    partLength = end - cursor;
                }
                source = cursor - g_destination;
            } else if(g_previousHeader && cursor == g_previousHeader + APPLET_FLAGS_OFFSET) {
                partLength = 1;
                source = 4;
            } else {
                if(cursor < g_destination && g_destination < end) {
                    partLength = g_destination - cursor;
                }
                if(g_previousHeader && cursor < g_previousHeader + APPLET_FLAGS_OFFSET &&
                   g_previousHeader + APPLET_FLAGS_OFFSET < cursor + partLength) {
                    partLength = g_previousHeader + APPLET_FLAGS_OFFSET - cursor;
                }
            }
            if(!AddPart(&activation, source, cursor - step->target, partLength)) {
                return APPLET_INSTALL_INVALID;
            }
            cursor += partLength;
        }
        step->count = activation.image.partCount - step->first;
    }
    activation.image.catalogOffset =
        activation.image.partOffset + activation.image.partCount * sizeof(RecoveryPart);
    activation.extra.mirrorOffset = activation.image.catalogOffset +
                                    activation.image.catalogCount * sizeof(RecoveryCatalog) +
                                    sizeof(RecoveryExtra);
    if(!CompactionMirrors(&g_installService, activation.extra.metadataEnd, NULL, NULL,
                          &activation.extra.mirrorCount) ||
       activation.extra.mirrorCount > 4096) {
        return COMPACTION_LIMIT;
    }
    activation.literalOffset =
        activation.extra.mirrorOffset + activation.extra.mirrorCount * sizeof(RecoveryMirror);
    activation.extra.bytes = sizeof activation.extra +
                             activation.extra.mirrorCount * sizeof(RecoveryMirror) +
                             sizeof activation.literals;
    activation.image.bytes = activation.literalOffset + sizeof activation.literals;
    activation.image.capsuleOffset = activation.image.bytes;
    activation.literals[0] = NATIVE_APPLET_MAGIC;
    activation.literals[1] = REMOVED_FLAGS_WORD;
    for(unsigned i = 0; i < activation.image.partCount; ++i) {
        if(activation.parts[i].source < 8) {
            activation.parts[i].source += activation.bank + 0x88 + activation.literalOffset;
        }
    }
    activation.extra.action = RECOVERY_ACTION_INSTALL;
    activation.extra.owner = g_appletId;
    activation.extra.file = g_installService.firmware.ramIds;
    activation.extra.extent = g_expectedBytes;
    activation.extra.checksum = ~g_inputCrc;
    uint32_t used, limit, heapSlot;
    if(!UsbFilesRamTail(&used, &limit, &heapSlot)) {
        return APPLET_INSTALL_RAM;
    }
    uint32_t heap = g_installService.store.layout.ramTop;
    for(unsigned i = 0; i < activation.image.catalogCount; ++i) {
        if(activation.catalog[i].ram > heap - g_installService.store.layout.ramBase) {
            return APPLET_INSTALL_RAM;
        }
        heap -= activation.catalog[i].ram;
    }
    if(heap < used || heapSlot != g_installService.firmware.ramStartup - 8) {
        return APPLET_INSTALL_RAM;
    }
    activation.extra.semantic = heap;
    activation.extra.serial = g_destination;
    activation.image.previousStartup = FILE_MANAGER_APPLET_ID;
    return ArchiveJournalPublish(&g_installService, &activation.image, EmitInstallPlan, &activation,
                                 NULL, NULL);
}

int32_t AppletInstallFinish(void) {
    if(!g_receiving || g_receivedBytes != g_expectedBytes || g_receivedBytes < sizeof g_header) {
        return FailUpload(APPLET_INSTALL_INVALID);
    }
    uint32_t footer =
        Read32(g_destination + g_expectedBytes - 4) == 0xcafefeed   ? g_expectedBytes - 4
        : Read32(g_destination + g_expectedBytes - 6) == 0xcafefeed ? g_expectedBytes - 6
                                                                    : 0;
    if(!footer || ReadHeader32(g_header + APPLET_CALLBACK_OFFSET) > footer - 2 ||
       (ReadHeader32(g_header + 12) && ReadHeader32(g_header + 12) >= footer)) {
        return FailUpload(APPLET_INSTALL_INVALID);
    }
    uint32_t crc = 0xffffffff;
    for(uint32_t i = 0; i < g_expectedBytes; ++i) {
        crc = ArchiveCRCByte(crc, i < 4 ? g_header[i] : UsbFilesMemoryByte(g_destination + i));
    }
    if(~crc != ~g_inputCrc) {
        return FailUpload(FLASH_ENGINE_VERIFY);
    }
    if(g_appletId == FILE_MANAGER_APPLET_ID) {
        bool compatible = false;
        for(uint32_t offset = SCANNER_PREFIX_BYTES;
            offset + sizeof g_upgradeContract <= g_expectedBytes - 4; ++offset) {
            unsigned i = 0;
            while(i < sizeof g_upgradeContract &&
                  UsbFilesMemoryByte(g_destination + offset + i) == g_upgradeContract[i]) {
                ++i;
            }
            if(i == sizeof g_upgradeContract) {
                compatible = true;
                break;
            }
        }
        if(!compatible) {
            return FailUpload(APPLET_INSTALL_INVALID);
        }
    }
    /* Recheck admission after the transfer, before any activation is durable. */
    FileClose();
    uint32_t oldRam = g_previousHeader ? Read32(g_previousHeader + 8) : 0,
             newRam = ReadHeader32(g_header + 8);
    if(newRam > oldRam && newRam - oldRam > FileGetFreeSpace()) {
        return FailUpload(APPLET_INSTALL_RAM);
    }
    /* The last native allocation may own all remaining RAM. Snapshot only
     * after image verification; the consent already warns that undo is lost.
     * This shrinks slack before the handoff lowers the file/A5 boundary. */
    if(FileSetCurrentLength(FILE_LENGTH_SNAPSHOT_ALL) < 0 || !HasRoomForAppletRam(newRam, oldRam)) {
        return FailUpload(APPLET_INSTALL_RAM);
    }
    int32_t status = PublishInstallPlan();
    if(status) {
        return FailUpload(status);
    }
    g_receiving = false;
    g_pending = true;
    return 0;
}

int32_t AppletInstallRecover(void) {
    ArchiveService service;
    int32_t status = ArchiveServiceInspect(&service);
    if(status && status != ARCHIVE_JOURNAL_PENDING) {
        return 0;
    }
    const RecoveryImage* image;
    status = ArchiveJournalCurrent(&service, &image);
    if(status || !image) {
        return status;
    }
    const RecoveryExtra* extra = ArchiveJournalExtra(image);
    if(image->done || image->handoff == 0xffffffffu) {
        CompactionStart(&service);
    }
    if(!extra || extra->action != RECOVERY_ACTION_INSTALL || image->handoff != RECOVERY_ACK) {
        return 0;
    }
    if(Read32(extra->serial) != NATIVE_APPLET_MAGIC || Read32(extra->serial + 4) != extra->extent ||
       Read16(extra->serial + 20) != extra->owner ||
       ArchiveMemoryCRC(extra->serial, extra->extent) != extra->checksum) {
        return FLASH_ENGINE_VERIFY;
    }
    status = CompactionFinish(&service, image);
    return status ? status : 1;
}

void AppletInstallRestart(void) {
    CompactionStart(&g_installService);
}
