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

typedef void (*ArchiveProgress)(uint32_t completed, uint32_t total, void* context);
typedef int32_t (*ArchiveIntent)(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint16_t,
                                 ArchiveProgress, void*);

typedef struct {
    FlashDevice device;
    AppletLayout layout;
    uint32_t limit, append, cleanEnd, records, deleted, damaged, nextSerial;
    bool dirty, readOnly;
    ArchiveIntent intent;
    void* intentContext;
} ArchiveStore;

bool ArchiveNativeRead(uint32_t address, uint32_t ramBegin, uint32_t ramEnd, ArchiveRecord* record,
                       uint32_t* data);
/* The caller has already established ownership/provisioning. limit excludes
 * BOTH journal banks and scratch. This function never grants that ownership. */
int32_t ArchiveStoreOpen(ArchiveStore* store, const FlashDevice* device, const AppletLayout* layout,
                         uint32_t limit);
uint32_t ArchiveStoreAvailable(const ArchiveStore* store);
bool ArchiveStoreFind(const ArchiveStore* store, uint32_t ordinal, ArchiveRecord* record);
int32_t ArchiveStoreBackup(ArchiveStore* store, uint16_t owner, uint32_t nativeEntry,
                           ArchiveProgress progress, void* context, uint32_t* published);
int32_t ArchiveStoreDelete(ArchiveStore* store, uint32_t address);
#endif
