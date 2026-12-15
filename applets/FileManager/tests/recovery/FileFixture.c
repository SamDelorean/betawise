#include "os3k.h"
#define OBSERVE ((volatile uint32_t*)(TEST_MAIL + 0x20))
#define LENGTH 131072u

__attribute__((section(".entry"))) int32_t FileFixture(uint32_t verify) {
    uint8_t bytes[256];
    /* Tiny callbacks have no SDK CRT to select a folder. The first call
     * legitimately returns the previous sentinel -1; confirm the selection. */
    FileSetFolder(1, 0);
    int32_t previous = FileSetFolder(1, 0);
    OBSERVE[1] = previous;
    if(previous != 1) {
        return -101;
    }
    int32_t id;
    if(!verify) {
        id = FileCreate(0, "Recovery test", LENGTH, LENGTH);
        if(id != 1) {
            return -102;
        }
        OBSERVE[0] = id;
        for(uint32_t offset = 0; offset < LENGTH; offset += sizeof bytes) {
            for(unsigned i = 0; i < sizeof bytes; ++i) {
                bytes[i] = (offset + i) * 13 + ((offset + i) >> 8) * 7;
            }
            if(FileWriteBuffer(id, bytes, sizeof bytes, FILE_WRITE_APPEND) != sizeof bytes) {
                return -103;
            }
        }
    } else {
        id = 1;
    }
    if(FileQuerySize(id) != LENGTH) {
        return -104;
    }
    if(FileSeek(id, 0, FILE_SEEK_START) < 0) {
        return -105;
    }
    for(uint32_t offset = 0; offset < LENGTH; offset += sizeof bytes) {
        if(FileReadBuffer(id, bytes, sizeof bytes) != sizeof bytes) {
            return -106;
        }
        for(unsigned i = 0; i < sizeof bytes; ++i) {
            if(bytes[i] != (uint8_t)((offset + i) * 13 + ((offset + i) >> 8) * 7)) {
                return -107;
            }
        }
    }
    OBSERVE[8] = FileGetCapacity(id);
    return 0;
}
