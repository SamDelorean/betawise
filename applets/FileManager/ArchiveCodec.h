#ifndef FILE_MANAGER_ARCHIVE_CODEC_H
#define FILE_MANAGER_ARCHIVE_CODEC_H
#include "ArchiveRecord.h"

enum { NSYM = 286, NDIST = 20, ARCHIVE_HISTORY = 1024 };
typedef struct {
    uint32_t stored, checksum, storedChecksum;
    uint16_t codes[NSYM];
    uint8_t lengths[NSYM], codec;
} ArchiveEncoding;
typedef bool (*ArchiveSink)(void*, uint8_t);
bool ArchiveCodecPrepare(uint32_t, uint32_t, ArchiveEncoding*);
bool ArchiveCodecEmit(uint32_t, uint32_t, const ArchiveEncoding*, ArchiveSink, void*);

/* Verify without destination RAM, retaining only the native encoder window. */
bool ArchiveVerifyDeflate(const ArchiveRecord* record);
bool ArchiveDecode(const ArchiveRecord* record, uint8_t* output, ArchiveProgress progress,
                   void* context);
/* NULL output counts all members without trusting ISIZE. Only the
 * materializing pass can verify each expanded member's CRC. Capacity failure sets written to
 * UINT32_MAX. */
bool ArchiveGzipDecode(uint32_t src, uint32_t bytes, uint8_t* dst, uint32_t capacity,
                       uint32_t* written);
#endif
