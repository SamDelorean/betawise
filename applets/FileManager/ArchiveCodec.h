#ifndef FILE_MANAGER_ARCHIVE_CODEC_H
#define FILE_MANAGER_ARCHIVE_CODEC_H
#include "ArchiveRecord.h"

/* All workspace is borrowed from the caller's stack, never retained A5 or
 * heap. Tree construction returns before a sink can invoke the RAM worker. */
typedef struct {
    uint32_t stored, checksum, storedChecksum;
    uint16_t codes[256];
    uint8_t lengths[256], prefix[ARCHIVE_INLINE_BYTES], codec;
} ArchiveEncoding;

typedef bool (*ArchiveSink)(void* context, uint8_t byte);
bool ArchiveCodecPrepare(uint32_t source, uint32_t length, ArchiveEncoding* encoding);
bool ArchiveCodecEmit(uint32_t source, uint32_t length, const ArchiveEncoding* encoding,
                      ArchiveSink sink, void* context);

/* Canonical dictionaries store sixteen BE16 counts, then symbols ordered by
 * width and byte value. MSB-first code bits follow, with zero low padding. */
typedef struct {
    const ArchiveRecord* record;
    uint32_t offset, produced, base;
    uint16_t counts[16], first[16], start[16], buffer;
    uint16_t fast[256];
    uint8_t symbols[256];
    uint8_t bits;
} ArchiveDecoder;

bool ArchiveDecodeBegin(ArchiveDecoder* decoder, const ArchiveRecord* record);
bool ArchiveDecodeRead(ArchiveDecoder* decoder, void* bytes, uint32_t count);
#endif
