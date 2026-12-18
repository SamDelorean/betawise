#ifndef FILE_MANAGER_COMPACTION_H
#define FILE_MANAGER_COMPACTION_H
#include "ArchiveService.h"
#define FILE_MANAGER_APPLET_ID 0xa1f1u

enum { COMPACTION_NOTHING = 1, COMPACTION_LIMIT = -80, COMPACTION_CHANGED = -81 };

typedef struct {
    ArchiveService* service;
    DwnRecord record, next;
    uint32_t oldTail, newTail, freeBytes, changed;
} Compaction;

int32_t CompactionPrepare(Compaction*, ArchiveService*);
int32_t CompactionPublish(Compaction* plan, ArchiveProgress progress, void* context);
/* Uses a tiny RAM trampoline with a fresh stack; never returns to moved ROM. */
void CompactionStart(const ArchiveService* service) __attribute__((noreturn));
int32_t DwnInstall(ArchiveService*, uint32_t, uint32_t, uint32_t);
#endif
