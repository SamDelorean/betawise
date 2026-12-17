#ifndef FILE_MANAGER_ARCHIVE_FILES_H
#define FILE_MANAGER_ARCHIVE_FILES_H
#include "ArchiveStore.h"

enum {
    ARCHIVE_FILE_SPACE = -50,
    ARCHIVE_FILE_TAG = -51,
    ARCHIVE_FILE_OWNER = -52,
    ARCHIVE_FILE_TARGET = -53,
    ARCHIVE_FILE_TEXT = -54
};

/* The caller authorizes protected access and replacement. The archive remains
 * untouched on every failure; replacement may leave an empty RAM destination.
 * Applet indices are resolved fresh from the persistent owner ID. */
int32_t ArchiveFileEntry(uint16_t applet, uint16_t id, uint32_t* entry);
int32_t ArchiveFileRestore(ArchiveStore* store, uint32_t address, uint16_t replace,
                           bool removeArchive, ArchiveProgress progress, void* context,
                           uint16_t* restored);
#endif
