#ifndef FILE_MANAGER_ARCHIVE_JOURNAL_H
#define FILE_MANAGER_ARCHIVE_JOURNAL_H
#include "ArchiveService.h"
#include "Recovery.h"
#include "ArchiveReceipt.h"

enum { ARCHIVE_JOURNAL_INVALID = -70, ARCHIVE_JOURNAL_PENDING = -71, ARCHIVE_JOURNAL_FULL = -72 };

typedef bool (*JournalSink)(void* context, uint8_t byte);
typedef bool (*JournalEmit)(void* context, const RecoveryImage* image, JournalSink sink,
                            void* sinkContext);
/* No valid journal means initial generation zero, receipts in bank zero. */
int32_t ArchiveJournalCurrent(const ArchiveService* service, const RecoveryImage** image);
const RecoveryExtra* ArchiveJournalExtra(const RecoveryImage* image);
void ArchiveJournalBase(const ArchiveService* service, RecoveryImage* image, RecoveryExtra* extra);
/* Emit header words in BE order on the native target. Used by all publishers. */
bool ArchiveJournalWords(const void* words, uint32_t bytes, JournalSink sink, void* context);
int32_t ArchiveJournalPublish(ArchiveService* service, RecoveryImage* image, JournalEmit emit,
                              void* context, ArchiveProgress progress, void* progressContext);
int32_t ArchiveJournalIntent(void* service, uint32_t address, uint32_t bytes, uint32_t headerCRC,
                             uint32_t checksum, uint16_t owner, ArchiveProgress progress,
                             void* context);
int32_t ArchiveJournalIntentKind(ArchiveService* service, uint32_t address, uint32_t bytes,
                                 uint32_t headerCRC, uint32_t checksum, uint16_t kind,
                                 uint16_t owner, ArchiveProgress progress, void* context);
int32_t ArchiveJournalExtent(const ArchiveService* service, uint32_t address, uint32_t* end);
#endif
