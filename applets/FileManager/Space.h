#ifndef FILE_MANAGER_SPACE_H
#define FILE_MANAGER_SPACE_H
#include <stdint.h>
#include <stdbool.h>

/* Available RAM is file-allocator space (including reclaimable slack). ROM is
 * the contiguous installation tail, not holes requiring applet compaction. */
typedef struct {
    uint32_t ramTotal, ramFree, romTotal, romFree;
    bool ramKnown, romKnown;
} SpaceInfo;

void SpaceRead(SpaceInfo* info);
#endif
