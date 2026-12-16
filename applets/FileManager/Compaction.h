#ifndef FILE_MANAGER_COMPACTION_H
#define FILE_MANAGER_COMPACTION_H
#include "ArchiveJournal.h"
#define FILE_MANAGER_APPLET_ID 0xa1f1u

enum { COMPACTION_NOTHING = 1, COMPACTION_LIMIT = -80, COMPACTION_CHANGED = -81 };

typedef struct {
    ArchiveService* service;
    RecoveryImage image;
    RecoveryExtra extra;
    RecoveryStep steps[RECOVERY_MAX_STEPS];
    RecoveryCatalog catalog[31];
    uint32_t oldTail, newTail, dirtyEnd, freeBytes, changed, catalogMapped;
} Compaction;

/* Read-only until the caller confirms. action zero is manual cleanup. */
bool CompactionMirrors(ArchiveService* service, uint32_t metadataEnd, JournalSink sink,
                       void* context, uint32_t* count);
int32_t CompactionPrepare(Compaction* plan, ArchiveService* service, uint32_t action,
                          uint16_t owner, uint16_t file);
int32_t CompactionPublish(Compaction* plan, ArchiveProgress progress, void* context);
uint32_t CompactionSemantic(const ArchiveRecord* record);
/* Uses a tiny RAM trampoline with a fresh stack; never returns to moved ROM. */
void CompactionStart(const ArchiveService* service) __attribute__((noreturn));
const RecoveryImage* CompactionPending(ArchiveService* service, const RecoveryExtra** extra);
int32_t CompactionResume(ArchiveService* service, ArchiveProgress progress, void* context);
int32_t CompactionFinish(ArchiveService* service, const RecoveryImage* image);
#endif
