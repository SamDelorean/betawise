#ifndef FILE_MANAGER_ARCHIVE_RECEIPT_H
#define FILE_MANAGER_ARCHIVE_RECEIPT_H
#include <stdint.h>
#include <stdbool.h>
#define ARCHIVE_APPLET_KIND 0xf104u
#define ARCHIVE_RECEIPT_BYTES 32u
#define ARCHIVE_RECEIPT_AREA 8192u
#define ARCHIVE_RECEIPT_MAGIC 0x46525031u

/* Durable allocation ownership, before any record byte. Generation changes
 * whenever ROM compaction/checkpoint rotates the two journal banks. */
typedef struct {
    uint32_t generation, address, bytes, headerCRC, payloadCRC, kindOwner;
} ArchiveReceipt;

void ArchiveReceiptBuild(uint8_t bytes[32], const ArchiveReceipt* receipt);
bool ArchiveReceiptRead(uint32_t address, uint32_t generation, uint32_t begin, uint32_t end,
                        ArchiveReceipt* receipt);
#endif
