#include "ArchiveReceipt.h"
#include "ArchiveRecord.h"
#include "UsbFiles.h"

static uint32_t Read32(uint32_t address) {
    uint32_t value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        value = value << 8 | UsbFilesMemoryByte(address + i);
    }
    return value;
}

static void Put32(uint8_t* p, uint32_t value) {
    for(unsigned i = 0; i < 4; ++i) {
        p[i] = value >> (24 - i * 8);
    }
}

void ArchiveReceiptBuild(uint8_t bytes[32], const ArchiveReceipt* receipt) {
    Put32(bytes, ARCHIVE_RECEIPT_MAGIC);
    Put32(bytes + 4, receipt->generation);
    Put32(bytes + 8, receipt->address);
    Put32(bytes + 12, receipt->bytes);
    Put32(bytes + 16, receipt->headerCRC);
    Put32(bytes + 20, receipt->payloadCRC);
    Put32(bytes + 24, receipt->kindOwner);
    Put32(bytes + 28, ArchiveCRC(bytes, 28));
}

bool ArchiveReceiptRead(uint32_t address, uint32_t generation, uint32_t begin, uint32_t end,
                        ArchiveReceipt* receipt) {
    if(!receipt || Read32(address) != ARCHIVE_RECEIPT_MAGIC || Read32(address + 4) != generation ||
       ArchiveMemoryCRC(address, 28) != Read32(address + 28)) {
        return false;
    }
    receipt->generation = generation;
    receipt->address = Read32(address + 8);
    receipt->bytes = Read32(address + 12);
    receipt->headerCRC = Read32(address + 16);
    receipt->payloadCRC = Read32(address + 20);
    receipt->kindOwner = Read32(address + 24);
    return !(receipt->address & 1) && !(receipt->bytes & 1) && receipt->bytes >= 140 &&
           receipt->address >= begin && receipt->address <= end &&
           receipt->bytes <= end - receipt->address &&
           ((receipt->kindOwner >> 16) == ARCHIVE_FILE_KIND ||
            (receipt->kindOwner >> 16) == ARCHIVE_APPLET_KIND);
}
