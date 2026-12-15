#ifndef FILE_MANAGER_ARCHIVE_RECORD_H
#define FILE_MANAGER_ARCHIVE_RECORD_H
#include <stdint.h>
#include <stdbool.h>
#define ARCHIVE_FILE_KIND 0xf100u
#define ARCHIVE_HEADER_BYTES 136u
#define ARCHIVE_INLINE_BYTES 20u
#define ARCHIVE_RECORD_MAGIC 0x464d4130u
#define ARCHIVE_LIVE 0xffu
#define ARCHIVE_DELETED 0x7fu

enum { ARCHIVE_RAW = 0, ARCHIVE_HUFFMAN = 1, ARCHIVE_LZSS_RESERVED = 2 };

enum {
    ARCHIVE_RECORD_OK = 0,
    ARCHIVE_RECORD_INVALID = -30,
    ARCHIVE_RECORD_UNSUPPORTED = -31,
    ARCHIVE_RECORD_OTHER = -32
};

/* Native semantic fields only. Backing/mirror RAM pointers are never archived
 * as restore instructions. Capacity is provenance; allocation may differ. */
typedef struct {
    uint32_t length, saved, capacity, reserved, position;
    char password[7];
    uint8_t opaque;
    uint32_t flags;
    char name[16];
    uint16_t id, tag;
} ArchiveNative;

typedef char ArchiveNativeSize[sizeof(ArchiveNative) == 52 ? 1 : -1];

typedef struct {
    uint32_t address, size, stored, extent, checksum, storedChecksum, serial;
    uint16_t owner;
    uint8_t group, codec, layout, state;
    ArchiveNative native;
} ArchiveRecord;

uint32_t ArchiveCRCByte(uint32_t crc, uint8_t byte);
uint32_t ArchiveCRC(const void* data, uint32_t bytes);
uint32_t ArchiveMemoryCRC(uint32_t address, uint32_t bytes);
/* Build the eventual committed header. The writer publishes its first four
 * signature bytes only after body, footer and both checksums are verified. */
uint32_t ArchiveRecordSize(uint32_t stored, uint8_t layout);
uint32_t ArchiveRecordInline(const ArchiveRecord* record);
/* Return one bounded physical payload span, never the callback or footer. */
uint32_t ArchiveRecordSpan(const ArchiveRecord* record, uint32_t offset, uint32_t* bytes);
bool ArchiveRecordBuild(uint8_t header[ARCHIVE_HEADER_BYTES], const ArchiveRecord* record,
                        const void* inlineBytes);
int32_t ArchiveRecordRead(uint32_t address, uint32_t end, ArchiveRecord* record);
/* Unpublished, CRC-protected intent; never a visible/archive-live record.
 * Its bounded extent allows compaction to discard an interrupted append. */
int32_t ArchiveRecordPending(uint32_t address, uint32_t end, ArchiveRecord* record);
bool ArchiveRecordBytes(const ArchiveRecord* record, uint32_t offset, void* output, uint32_t count);
bool ArchiveRecordVerify(const ArchiveRecord* record);
#endif
