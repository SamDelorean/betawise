#ifndef FILE_MANAGER_ARCHIVE_RECORD_H
#define FILE_MANAGER_ARCHIVE_RECORD_H
#include <stdint.h>
#include <stdbool.h>
#define ARCHIVE_FILE_KIND 0xf100u
#define ARCHIVE_HEADER_BYTES 136u
#define ARCHIVE_LAYOUT 4u
#define ARCHIVE_RECORD_MAGIC 0x464d4130u
#define ARCHIVE_LIVE 0xffu
#define ARCHIVE_DELETED 0x7fu

enum { ARCHIVE_RAW = 0, ARCHIVE_DEFLATE = 1, ARCHIVE_GZIP = 2 };

enum {
    ARCHIVE_RECORD_OK = 0,
    ARCHIVE_RECORD_INVALID = -30,
    ARCHIVE_RECORD_UNSUPPORTED = -31,
    ARCHIVE_RECORD_OTHER = -32
};

typedef void (*ArchiveProgress)(uint32_t completed, uint32_t total, void* context);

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
    uint8_t group, codec, state;
    ArchiveNative native;
} ArchiveRecord;

uint32_t ArchiveCRCByte(uint32_t crc, uint8_t byte);
uint32_t ArchiveCRC(const void* data, uint32_t bytes);
uint32_t ArchiveMemoryCRC(uint32_t address, uint32_t bytes);
/* Build the eventual committed header. The writer publishes its first four
 * signature bytes only after body, footer and both checksums are verified. */
uint32_t ArchiveRecordSize(uint32_t stored);
/* External gzip objects preserve their USB filename in bytes 92..131.
 * The in-memory descriptor holds only the shortened editor name. */
#define ARCHIVE_GZIP_NAME 92u
#define ARCHIVE_NAME_BYTES 40u
bool ArchiveGzipNameValid(const char* name);
bool ArchiveGzipHeader(uint8_t* header, const ArchiveRecord* record, const char* name);
bool ArchiveRecordBuild(uint8_t header[ARCHIVE_HEADER_BYTES], const ArchiveRecord* record);
int32_t ArchiveRecordRead(uint32_t address, uint32_t end, ArchiveRecord* record);
/* Unpublished, CRC-protected intent; never a visible/archive-live record.
 * Its bounded extent allows compaction to discard an interrupted append. */
int32_t ArchiveRecordPending(uint32_t address, uint32_t end, ArchiveRecord* record);
bool ArchiveRecordBytes(const ArchiveRecord* record, uint32_t offset, void* output, uint32_t count);
bool ArchiveRecordVerify(const ArchiveRecord* record);
#endif
