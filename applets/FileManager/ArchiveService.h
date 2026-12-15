#ifndef FILE_MANAGER_ARCHIVE_SERVICE_H
#define FILE_MANAGER_ARCHIVE_SERVICE_H
#include "ArchiveStore.h"
#include "BootstrapInstall.h"
#include "FlashCatalog.h"

enum {
    ARCHIVE_SETUP_NEEDED = 1,
    ARCHIVE_SETUP_PENDING = 2,
    ARCHIVE_SETUP_SPACE = -60,
    ARCHIVE_SETUP_INVALID = -61,
    ARCHIVE_SETUP_OVERLAP = -62
};

typedef struct {
    FlashIdentity identity;
    FirmwareLayout firmware;
    BootstrapWorkspace workspace;
    ArchiveStore store;
} ArchiveService;

/* Inspect first; show actual reservation/risk before calling Install. Neither
 * focus nor inspection automatically programs recovery ROM. */
int32_t ArchiveServiceInspect(ArchiveService* service);
int32_t ArchiveServiceInstall(ArchiveService* service);
#endif
