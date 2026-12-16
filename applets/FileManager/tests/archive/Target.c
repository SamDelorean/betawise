#include "os3k.h"
#include "os3k_applet_internal.h"
#include "ArchiveService.h"
#include "ArchiveFiles.h"
#include "ArchiveUI.h"
#include "ArchiveCodec.h"
#include "Compaction.h"
#include "UsbFiles.h"
#include "AppletInstall.h"
#ifndef INSTALL_PADDING
#define INSTALL_PADDING 2
#endif
static volatile uint8_t InstallPadding[INSTALL_PADDING];
static volatile uint32_t InitCookie;
#define TEST_ID 0xa1f1
APPLET_HEADER_BEGIN
    APPLET_ID(TEST_ID)
    APPLET_NAME("Archive acceptance")
    APPLET_INFO("Disposable MAME archive qualification")
    APPLET_FLAGS(0x40)
    APPLET_VERSION(0, 1, "a")
    APPLET_LANGUAGE_EN_US
APPLET_HEADER_END

static ArchiveService Service;
static uint32_t Phase, SourceEntry, SourceDataCRC, WitnessCRC, Published, BackupAddress;
static uint16_t SourceId;
static uint32_t Compressible;

static uint32_t Memory32(uint32_t a) {
    uint32_t v = 0;
    for(unsigned i = 0; i < 4; ++i) {
        v = v << 8 | UsbFilesMemoryByte(a + i);
    }
    return v;
}

static uint8_t Pattern(uint32_t offset) {
    if(Compressible == 1) {
        return 'A';
    }
    if(Compressible == 2) {
        const uint16_t counts[] = {1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144};
        for(unsigned i = 0; i < 12; ++i) {
            if(offset < counts[i]) {
                return i;
            }
            offset -= counts[i];
        }
        return 'Z';
    }
    return offset * 13 + (offset >> 8) * 7;
}

static FileInfo_t SourceInfo;
static void* BoundData;
static void* ClipboardData;
static uint32_t ClipboardLength, ClipboardCapacity, ClipboardPosition;
static uint32_t BoundLength, BoundCapacity, BoundPosition;

static volatile uint32_t* Mail(void) {
    uint32_t hw = 0;
    CallSysInt(0, SYS_INT_GET_HW_LEVEL, &hw);
    return (volatile uint32_t*)(hw == 2 ? 0x7d800 : 0x3d800);
}

static int32_t Witness(void) {
    int32_t id = FileFindByTag(0x2e);
    uint32_t entry;
    if(id <= 0 || ArchiveFileEntry(AppletFindById(TEST_ID), id, &entry)) {
        return -101;
    }
    const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
    return n->length == 64 && n->saved_length == 512 &&
                   ArchiveMemoryCRC(n->data_address, 512) == WitnessCRC
               ? 0
               : -102;
}

static int32_t Create(void) {
    uint32_t app = AppletFindById(TEST_ID);
    FileSetFolder(app, NULL);
    int32_t created = FileCreate(0, "Archive source", 512, 131072);
    if(created <= 0 || created > 65535) {
        return -103;
    }
    SourceId = created;
    uint8_t bytes[256] __attribute__((aligned(2)));
    for(uint32_t offset = 0; offset < 131072; offset += sizeof bytes) {
        for(unsigned i = 0; i < sizeof bytes; ++i) {
            bytes[i] = Pattern(offset + i);
        }
        if(FileWriteBuffer(SourceId, bytes, sizeof bytes, FILE_WRITE_APPEND) != sizeof bytes) {
            return -104;
        }
    }
    if(FileAccessTag(SourceId, 0x2d, NULL) || FileAccessPassword(SourceId, "secret", 0) < 0) {
        return -105;
    }
    int32_t witness = FileCreate(0, "Witness", 512, 512);
    if(witness <= 0) {
        return -106;
    }
    if(FileAccessTag(witness, 0x2e, NULL) || FileOpen(witness, FILE_OPEN_KEEP_POSITION) < 0) {
        return -107;
    }
    for(unsigned i = 0; i < sizeof bytes; ++i) {
        bytes[i] = i ^ 0x5a;
    }
    for(unsigned i = 0; i < 2; ++i) {
        if(FileWriteBuffer(witness, bytes, sizeof bytes, FILE_WRITE_APPEND) != sizeof bytes) {
            return -108;
        }
    }
    if(FileSetCurrentLength(64) != 64) {
        return -109;
    }
    uint32_t entry;
    if(ArchiveFileEntry(app, witness, &entry)) {
        return -110;
    }
    WitnessCRC = ArchiveMemoryCRC(((FileInfo_t*)(uintptr_t)entry)->data_address, 512);
    if(FileOpen(SourceId, FILE_OPEN_KEEP_POSITION) < 0 || FileSetCurrentLength(65539) != 65539 ||
       FileSeek(SourceId, 17, FILE_SEEK_START) != 17) {
        return -111;
    }
    if(!FileBindState(SourceId, &BoundData, &BoundLength, &BoundCapacity, &BoundPosition)) {
        return -112;
    }
    if(ArchiveFileEntry(app, SourceId, &SourceEntry)) {
        return -113;
    }
    ((FileInfo_t*)(uintptr_t)SourceEntry)->unknown_1f = 0x5a;
    SourceInfo = *(FileInfo_t*)(uintptr_t)SourceEntry;
    if(SourceInfo.saved_length != 131072) {
        return -114;
    }
    /* Native FileOpen can snapshot every saved length on its low-slack path.
     * Construct the retained witness extent after all fixture opens; the full
     * 512 bytes were written and its reservation still owns them. */
    if(ArchiveFileEntry(app, witness, &entry)) {
        return -115;
    }
    ((FileInfo_t*)(uintptr_t)entry)->saved_length = 512;
    SourceDataCRC = ArchiveMemoryCRC(SourceInfo.data_address, 131072);
    if(!FileBindState(FILE_ID_CLIPBOARD, &ClipboardData, &ClipboardLength, &ClipboardCapacity,
                      &ClipboardPosition)) {
        return -116;
    }
    return Witness();
}

static void Progress(uint32_t done, uint32_t total, void* context) {
    (void)total;
    (void)context;
    Mail()[3] = done;
}

static int32_t Run(void) {
    int32_t status = ArchiveServiceInspect(&Service);
    if(status != ARCHIVE_SETUP_NEEDED) {
        return -120;
    }
    status = ArchiveServiceInstall(&Service);
    if(status) {
        return status;
    }
    status = Create();
    if(status) {
        return status;
    }
    BackupAddress = Service.store.append;
    Phase = 1;
    Mail()[2] = 1;
    status = ArchiveStoreBackup(&Service.store, TEST_ID, SourceEntry, Progress, NULL, &Published);
    if(status) {
        return status;
    }
    if(memcmp(&SourceInfo, (const void*)(uintptr_t)SourceEntry, sizeof SourceInfo) ||
       SourceDataCRC != ArchiveMemoryCRC(SourceInfo.data_address, 131072)) {
        return -121;
    }
    status = Witness();
    if(status) {
        return status;
    }
    ArchiveRecord record;
    if(!ArchiveStoreFind(&Service.store, 0, &record)) {
        return -122;
    }
    Mail()[8] = 0x56465931;
    bool verified = ArchiveRecordVerify(&record);
    Mail()[8] = 0x56465932;
    ArchiveDecoder decoder;
    uint8_t decoded[256];
    Mail()[8] = 0x44434431;
    if(!ArchiveDecodeBegin(&decoder, &record)) {
        return -122;
    }
    for(uint32_t i = 0; i < record.extent; i += sizeof decoded) {
        if(!ArchiveDecodeRead(&decoder, decoded, sizeof decoded)) {
            return -122;
        }
    }
    Mail()[8] = 0x44434432;
    Mail()[9] = record.codec;
    Mail()[10] = record.stored;
    if(record.address != Published || !verified ||
       record.codec != (Compressible ? ARCHIVE_HUFFMAN : ARCHIVE_RAW) ||
       record.native.saved != 131072 || record.native.length != 65539 ||
       record.native.position != 17 || record.native.tag != 0x2d || record.native.opaque != 0x5a ||
       strcmp(record.native.password, "secret")) {
        return -122;
    }
    if(FileDelete(SourceId)) {
        return -123;
    }
    void* pointer = BoundData;
    uint32_t length = BoundLength, capacity = BoundCapacity, position = BoundPosition;
    uint16_t restored = 0;
    status = ArchiveFileRestore(&Service.store, Published, 0, false, Progress, NULL, &restored);
    if(status) {
        return status;
    }
    if(!restored || restored == record.native.id || pointer != BoundData || length != BoundLength ||
       capacity != BoundCapacity || position != BoundPosition) {
        return -124;
    }
    uint32_t entry;
    if(ArchiveFileEntry(AppletFindById(TEST_ID), restored, &entry)) {
        return -125;
    }
    const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
    if(n->length != 65539 || n->saved_length != 131072 || n->position != 17 ||
       n->unknown_1f != 0x5a || n->data_address_mirror || n->length_mirror || n->capacity_mirror ||
       n->position_mirror || ArchiveMemoryCRC(n->data_address, 131072) != SourceDataCRC ||
       strcmp(n->password, "secret")) {
        return -126;
    }
    status = Witness();
    if(status) {
        return status;
    }
    if(FileAccessTag(restored, 0x81, NULL) || FileUpdateFlags(restored, 6, 1) < 0) {
        return -127;
    }
    status =
        ArchiveFileRestore(&Service.store, Published, restored, true, Progress, NULL, &restored);
    if(status) {
        return status;
    }
    if(ArchiveFileEntry(AppletFindById(TEST_ID), restored, &entry)) {
        return -128;
    }
    n = (const FileInfo_t*)(uintptr_t)entry;
    if(n->tag != 0x81 || !(n->flags & 2) || n->length != 65539 || n->saved_length != 131072 ||
       ArchiveMemoryCRC(n->data_address, 131072) != SourceDataCRC || Service.store.records ||
       Service.store.deleted != 1) {
        return -129;
    }
    status = Witness();
    if(status) {
        return status;
    }
    Phase = 2;
    return 0;
}

static int32_t VerifyInterrupted(uint32_t restored) {
    if(Phase != 1) {
        return -140;
    }
    int32_t status = ArchiveServiceInspect(&Service);
    if(status) {
        return status;
    }
    uint32_t app = AppletFindById(TEST_ID);
    FileSetFolder(app, NULL);
    int32_t id = FileFindByTag(restored ? 0x81 : 0x2d);
    uint32_t entry;
    if(id <= 0 || ArchiveFileEntry(app, id, &entry)) {
        return -141;
    }
    const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
    if(n->length != 65539 || n->saved_length != 131072 || n->position != 17 ||
       n->unknown_1f != 0x5a || strcmp(n->password, "secret") ||
       ArchiveMemoryCRC(n->data_address, 131072) != SourceDataCRC) {
        return -142;
    }
    status = Witness();
    if(status) {
        return status;
    }
    ArchiveRecord record;
    status = ArchiveRecordRead(BackupAddress, Service.store.limit, &record);
    if(status) {
        if(restored || Service.store.records) {
            return -143;
        }
        /* A cut before the first header data byte leaves the entire tail
         * blank. An absent/torn/committed receipt alone is not dirty data. */
        if(!Service.store.dirty) {
            if(Service.store.append != BackupAddress) {
                return -143;
            }
            uint32_t bytes = ArchiveRecordSize(Compressible == 1   ? 16417
                                               : Compressible == 2 ? 16551
                                                                   : 131072,
                                               1);
            for(uint32_t i = 0; i < bytes; ++i) {
                if(UsbFilesMemoryByte(BackupAddress + i) != 255) {
                    return -143;
                }
            }
        }
    } else {
        if(!ArchiveRecordVerify(&record) || record.checksum != SourceDataCRC ||
           Service.store.records != (record.state == ARCHIVE_LIVE ? 1u : 0u)) {
            return -144;
        }
    }
    return 0;
}

static __attribute__((noinline)) int32_t StageCompaction(void) {
    int32_t status = ArchiveServiceInspect(&Service);
    if(status == ARCHIVE_SETUP_NEEDED) {
        status = ArchiveServiceInstall(&Service);
    }
    if(status) {
        return status;
    }
    Compressible = 1;
    status = Create();
    if(status) {
        return status;
    }
    uint32_t first;
    status = ArchiveStoreBackup(&Service.store, TEST_ID, SourceEntry, NULL, NULL, &first);
    if(status) {
        return status;
    }
    status = ArchiveStoreBackup(&Service.store, TEST_ID, SourceEntry, NULL, NULL, &Published);
    if(status) {
        return status;
    }
    return ArchiveStoreDelete(&Service.store, first);
}

static __attribute__((noinline)) int32_t StartCompaction(uint32_t action) {
    int32_t status = ArchiveServiceInspect(&Service);
    if(status) {
        return status;
    }
    Compaction plan;
    FileSetFolder(AppletFindById(TEST_ID), NULL);
    SourceId = FileFindByTag(0x2d);
    status = CompactionPrepare(&plan, &Service, action, TEST_ID, SourceId);
    Mail()[14] = plan.catalogMapped;
    Mail()[15] = plan.image.catalogCount;
    Mail()[21] = (uintptr_t)FileAccessName(FILE_ID_CLIPBOARD, NULL, 0);
    Mail()[22] = plan.extra.metadataEnd;
    Mail()[11] = plan.image.stepCount;
    Mail()[12] = plan.changed;
    Mail()[13] = plan.image.partCount;
    if(status) {
        return status;
    }
    status = CompactionPublish(&plan, NULL, NULL);
    if(status) {
        return status;
    }
    CompactionStart(&Service);
}

static __attribute__((noinline)) int32_t VerifyCompaction(void) {
    int32_t status = ArchiveServiceInspect(&Service);
    if(status) {
        return status;
    }
    const RecoveryExtra* extra;
    const RecoveryImage* pending = CompactionPending(&Service, &extra);
    uint32_t action = pending ? extra->action : 0;
    if(action) {
        status = CompactionResume(&Service, NULL, NULL);
        if(status) {
            return status;
        }
        status = ArchiveServiceInspect(&Service);
        if(status) {
            return status;
        }
    }
    if(Service.store.records != (action ? 2u : 1u) || Service.store.deleted) {
        return -160;
    }
    if(action) {
        ArchiveRecord latest;
        if(!ArchiveStoreFind(&Service.store, 1, &latest) || latest.serial != 3 ||
           latest.extent != 65539 || !ArchiveRecordVerify(&latest)) {
            return -166;
        }
    }
    ArchiveRecord r;
    if(!ArchiveStoreFind(&Service.store, 0, &r) || r.serial != 2 || !ArchiveRecordVerify(&r)) {
        return -161;
    }
    uint32_t app = AppletFindById(TEST_ID);
    FileSetFolder(app, NULL);
    int32_t id = FileFindByTag(0x2d);
    uint32_t entry;
    if(action == RECOVERY_ACTION_ARCHIVE) {
        if(id > 0) {
            return -167;
        }
    } else {
        if(id <= 0 || ArchiveFileEntry(app, id, &entry)) {
            return -162;
        }
        const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
        if(n->length != 65539 || n->saved_length != 65539 || n->position != 17 ||
           strcmp(n->password, "secret") || n->data_address_mirror || n->length_mirror ||
           n->capacity_mirror || n->position_mirror) {
            return -163;
        }
        uint32_t currentCRC = 0xffffffff;
        for(unsigned i = 0; i < 65539; ++i) {
            currentCRC = ArchiveCRCByte(currentCRC, 'A');
        }
        if(ArchiveMemoryCRC(n->data_address, 65539) != ~currentCRC) {
            return -163;
        }
    }
    const FileInfo_t* n;
    id = FileFindByTag(0x2e);
    if(id <= 0 || ArchiveFileEntry(app, id, &entry)) {
        return -164;
    }
    n = (const FileInfo_t*)(uintptr_t)entry;
    uint32_t crc = 0xffffffff;
    uint32_t clipboard;
    if(!UsbFilesClipboard(&clipboard)) {
        return -168;
    }
    const FileInfo_t* cb = (const FileInfo_t*)(uintptr_t)clipboard;
    if(cb->data_address_mirror || cb->length_mirror || cb->capacity_mirror || cb->position_mirror) {
        return -169;
    }
    for(unsigned i = 0; i < 512; ++i) {
        crc = ArchiveCRCByte(crc, (i & 255) ^ 0x5a);
    }
    return n->length == 64 && n->saved_length == 64 &&
                   ArchiveMemoryCRC(n->data_address, 512) == ~crc
               ? 0
               : -165;
}

static __attribute__((noinline)) int32_t JournalRollover(void) {
    int32_t status = ArchiveServiceInspect(&Service);
    if(status == ARCHIVE_SETUP_NEEDED) {
        status = ArchiveServiceInstall(&Service);
    }
    if(status) {
        return status;
    }
    for(unsigned i = 0; i < 257; ++i) {
        status = ArchiveJournalIntent(&Service, Service.store.append, 140, 0x12340000 + i, i,
                                      TEST_ID, NULL, NULL);
        if(status) {
            return status;
        }
    }
    const RecoveryImage* image;
    status = ArchiveJournalCurrent(&Service, &image);
    if(status || !image || image->generation != 1 || image->done ||
       image->handoff != RECOVERY_ACK) {
        return -170;
    }
    uint32_t end;
    status = ArchiveJournalExtent(&Service, Service.store.append, &end);
    return status ? status : end == Service.store.append + 140 ? 0 : -171;
}

static __attribute__((noinline)) int32_t LimitCompaction(void) {
    int32_t status = ArchiveServiceInspect(&Service);
    Compaction plan;
    if(!status) {
        status = CompactionPrepare(&plan, &Service, 0, 0, 0);
    }
    return status == COMPACTION_LIMIT ? 0 : -172;
}

static __attribute__((noinline)) int32_t VerifyInstallation(bool retired) {
    if(InstallPadding[INSTALL_PADDING - 1]) {
        return -180;
    }
    int32_t status = AppletInstallRecover();
    if(status < 0 || (!retired && status != 1)) {
        return status ? status : -181;
    }
    if(ArchiveServiceInspect(&Service)) {
        return -182;
    }
    if(Service.store.records != 1 || Service.store.deleted != 1) {
        return -183;
    }
    ArchiveRecord r;
    if(!ArchiveStoreFind(&Service.store, 0, &r) || !ArchiveRecordVerify(&r)) {
        return -184;
    }
    uint32_t app = AppletFindById(TEST_ID);
    FileSetFolder(app, NULL);
    uint32_t entry;
    int32_t id = FileFindByTag(0x2d);
    if(id <= 0 || ArchiveFileEntry(app, id, &entry)) {
        return -185;
    }
    const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
    uint32_t crc = 0xffffffff;
    for(unsigned i = 0; i < 65539; ++i) {
        crc = ArchiveCRCByte(crc, 'A');
    }
    if(n->length != 65539 || n->saved_length != 65539 || n->position != 17 ||
       strcmp(n->password, "secret") || ArchiveMemoryCRC(n->data_address, 65539) != ~crc ||
       n->data_address_mirror || n->length_mirror || n->capacity_mirror || n->position_mirror) {
        return -186;
    }
    uint32_t cb;
    if(!UsbFilesClipboard(&cb)) {
        return -187;
    }
    n = (const FileInfo_t*)(uintptr_t)cb;
    if(n->length || n->data_address_mirror || n->length_mirror || n->capacity_mirror ||
       n->position_mirror) {
        return -188;
    }
    id = FileFindByTag(0x2e);
    if(id <= 0 || ArchiveFileEntry(app, id, &entry)) {
        return -189;
    }
    n = (const FileInfo_t*)(uintptr_t)entry;
    crc = 0xffffffff;
    for(unsigned i = 0; i < 512; ++i) {
        crc = ArchiveCRCByte(crc, (i & 255) ^ 0x5a);
    }
    if(n->length != 64 || n->saved_length != 64 || ArchiveMemoryCRC(n->data_address, 512) != ~crc) {
        return -190;
    }
    return 0;
}

void ProcessMessage(Message_e message, uint32_t param, uint32_t* result) {
    *result = 0;
    if(message == MSG_INIT) {
        InitCookie = 0xabc00000 | ((const volatile AppletHeader_t*)&__header)->id;
        return;
    }
    uint32_t request = (uint32_t)message & 0x00ffffff;
    if(request >= 0xfa && request <= 0xfe) {
        int32_t status = 0;
        if(request == 0xfa) {
            InstallPadding[INSTALL_PADDING - 1] = 0xa5;
            status = StageCompaction();
            if(!status) {
                status = AppletInstallEnable(true);
            }
        } else if(request == 0xfb) {
            uint32_t handle;
            status = AppletInstallBegin(param, &handle);
            Mail()[2] = handle & ~APPLET_USB_HANDLE;
        } else if(request == 0xfc) {
            status = AppletInstallWrite((const uint8_t*)Mail() + 0x400, param);
        } else if(request == 0xfd) {
            if(param) {
                AppletInstallRestart();
            } else {
                status = AppletInstallFinish();
            }
        } else {
            status = VerifyInstallation(param != 0);
        }
        Mail()[1] = status;
        Mail()[0] = 0x41524348;
        return;
    }
    if(request == 0xf6) {
        uint32_t hw = 0;
        CallSysInt(0, SYS_INT_GET_HW_LEVEL, &hw);
        UsbLayout layout;
        if(!UsbLayoutDiscover(hw, (uintptr_t)_OS3K_AppletDirectory(), &layout)) return;
        UsbFilesBind(&layout);
        uint32_t used, heap, slot;
        bool valid = UsbFilesRamTail(&used, &heap, &slot);
        uint32_t expected = slot == 0x35de ? 0x7d800 : 0x3d800;
        uint32_t directory = slot == 0x35de ? 0xe0a : 0xd82;
        for(unsigned i = 1; i < 32; ++i) {
            uint32_t a = Memory32(directory + i * 4);
            if(a) {
                expected -= Memory32(a + 8);
            }
            if(a && (Memory32(a + 20) >> 16) == param) {
                uint32_t ids = directory + (hw == 2 ? 136 : 128);
                if((Memory32(ids + i * 2) >> 16) != param ||
                   Memory32(ids + 64 + i * 4) != Memory32(a + 16) || Memory32(ids + 192 + i * 4)) {
                    valid = false;
                }
            }
        }
        int32_t status =
            InitCookie == (0xabc00000u | param) && valid && heap == expected && used <= heap ? 0
                                                                                             : -191;
        if(!status && param == 0xb123) {
            FileClose();
            FileSetFolder(AppletFindById(param), NULL);
            int32_t id = FileCreate(0, "Installed child", 0, 512);
            uint32_t entry;
            static const char text[] = "New folder works";
            if(id <= 0 ||
               FileWriteBuffer(id, text, sizeof text, FILE_WRITE_APPEND) != sizeof text ||
               FileAccessTag(id, 0x31, NULL) ||
               ArchiveFileEntry(AppletFindById(param), id, &entry)) {
                status = -194;
            } else {
                const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
                if(n->length != sizeof text || ArchiveMemoryCRC(n->data_address, sizeof text) !=
                                                   ArchiveCRC(text, sizeof text)) {
                    status = -195;
                }
            }
        }
        Mail()[1] = status;
        return;
    }
    if(request == 0xf8) {
        int32_t status = AppletInstallRecover();
        uint32_t entry;
        if(!status) {
            status = ArchiveServiceInspect(&Service);
        }
        FileSetFolder(AppletFindById(TEST_ID), NULL);
        int32_t id = FileFindByTag(0x2d);
        if(!status && (id <= 0 || ArchiveFileEntry(AppletFindById(TEST_ID), id, &entry))) {
            status = -192;
        }
        if(!status) {
            const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)entry;
            uint32_t crc = 0xffffffff;
            for(unsigned i = 0; i < 65539; ++i) {
                crc = ArchiveCRCByte(crc, 'A');
            }
            if(InstallPadding[INSTALL_PADDING - 1] != 0xa5 || n->length != 65539 ||
               n->saved_length != (param ? 65539u : 131072u) ||
               ArchiveMemoryCRC(n->data_address, param ? 65539 : 131072) !=
                   (param ? ~crc : SourceDataCRC) ||
               !n->data_address_mirror || Service.store.records != 1 ||
               Service.store.deleted != 1) {
                status = -193;
            }
        }
        Mail()[1] = status;
        return;
    }
    if(request == 0xf9) {
        Mail()[1] = LimitCompaction();
        Mail()[0] = 0x41524348;
        return;
    }
    if(request == 0xf7) {
        Mail()[1] = JournalRollover();
        Mail()[0] = 0x41524348;
        return;
    }
    if(request == 0xf4 || request == 0xf5) {
        int32_t status = request == 0xf5 ? VerifyCompaction()
                         : param         ? StartCompaction(param - 1)
                                         : StageCompaction();
        Mail()[1] = status;
        Mail()[0] = 0x41524348;
        return;
    }
    if(request == 0xf3) {
        uint32_t app = AppletFindById(TEST_ID);
        FileSetFolder(app, NULL);
        int32_t status = 0;
        if(!param) {
            int32_t id = FileFindByTag(0x81);
            status = id <= 0 ? -150 : ArchiveFileEntry(app, id, &SourceEntry);
        } else if(param == 1) {
            status = ArchiveStoreBackup(&Service.store, TEST_ID, SourceEntry, NULL, NULL, NULL);
            status = status == FLASH_ENGINE_RANGE ? 0 : -151;
        } else {
            const FileInfo_t* n = (const FileInfo_t*)(uintptr_t)SourceEntry;
            status = ArchiveMemoryCRC(n->data_address, 131072) == SourceDataCRC ? Witness() : -152;
        }
        Mail()[1] = status;
        Mail()[0] = 0x41524348;
        return;
    }
    if(request == 0xf2) {
        static bool active = true;
        int32_t status = 0;
        if(!Phase) {
            status = Create();
            if(!status) {
                Phase = 3;
            }
        }
        if(!status) {
            if(!param) {
                ArchiveUIBackup(AppletFindById(TEST_ID), SourceId, false, &active);
            } else {
                ArchiveUIBrowse(&active);
            }
            status = Witness();
        }
        Mail()[1] = status;
        Mail()[0] = 0x41524348;
        return;
    }
    if(request != 0xf0 && request != 0xf1) {
        return;
    }
    if(request == 0xf0 && Phase) {
        return;
    }
    ClearScreen();
    SetCursorMode(CURSOR_MODE_HIDE);
    PutString("Archive acceptance");
    if(request == 0xf0) {
        Compressible = param;
    }
    int32_t status = request == 0xf0 ? Run() : VerifyInterrupted(param);
    Mail()[1] = status;
    Mail()[0] = 0x41524348;
}
