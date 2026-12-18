#ifndef FILE_MANAGER_ARCHIVE_STORE_H
#define FILE_MANAGER_ARCHIVE_STORE_H
#include "ArchiveRecord.h"
#include "AppletWalk.h"
#include "FlashEngine.h"

enum {
    ARCHIVE_STORE_FULL = -40,
    ARCHIVE_STORE_DIRTY = -41,
    ARCHIVE_STORE_SOURCE = -42,
    ARCHIVE_STORE_CORRUPT = -43,
    ARCHIVE_STORE_READ_ONLY = -44
};

typedef struct {
    FlashDevice device;
    AppletLayout layout;
    uint32_t limit, append, cleanEnd, records, deleted, damaged, nextSerial;
    uint32_t required; /* Complete measured record size for a failed local backup. */
    bool dirty, readOnly;
} ArchiveStore;

bool ArchiveNativeRead(uint32_t address, uint32_t ramBegin, uint32_t ramEnd, ArchiveRecord* record,
                       uint32_t* data);
/* The caller has already established ownership/provisioning. limit excludes
 * scratch. This function never grants that ownership. */
int32_t ArchiveStoreOpen(ArchiveStore* store, const FlashDevice* device, const AppletLayout* layout,
                         uint32_t limit);
uint32_t ArchiveStoreAvailable(const ArchiveStore* store);
uint32_t ArchiveStorePackedSpace(const ArchiveStore* store, uint32_t tail, uint32_t clearedEnd);
bool ArchiveStoreFind(const ArchiveStore* store, uint32_t ordinal, ArchiveRecord* record);
int32_t ArchiveStoreBackup(ArchiveStore* store, uint16_t owner, uint32_t nativeEntry,
                           ArchiveProgress progress, void* context, uint32_t* published);
/* Reopen the store before sizing an unpublished tail for compaction. */
uint32_t ArchiveStoreOrphanSize(const ArchiveStore* store);
/* Stream consecutive chunks to one erased tail, starting at offset zero. */
int32_t ArchiveStoreWriteGzip(ArchiveStore* store, uint32_t total, uint32_t offset,
                              const uint8_t* data, uint32_t bytes);
int32_t ArchiveStorePublishGzip(ArchiveStore* store, const char* name, uint32_t bytes,
                                uint32_t crc);
int32_t ArchiveStoreDelete(ArchiveStore* store, uint32_t address);
#endif
