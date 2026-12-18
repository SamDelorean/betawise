#ifndef FILE_MANAGER_DWN4_H
#define FILE_MANAGER_DWN4_H
#include <stdint.h>

/* Read-only installation binding, immediately preceding the 32-byte
 * SmallROM receipt. The worker can locate it from its bounds pointer. */
typedef struct {
    uint32_t begin, end, original, unit, first, ramBase, directory, ids, init, progress, startup,
        flashEnd;
    uint16_t unlock1, unlock2, mask;
    uint8_t family, width;
    uint32_t ramEnd, checksum;
} DwnConfig;

typedef struct {
    uint32_t source[3], crc;
    uint16_t length;
} __attribute__((packed, aligned(2))) DwnPart;

/* All offsets are from begin. oldEnd bounds cleanup even if disconnected
 * vendor data exists higher in the mapped range. q is the packed FM offset,
 * n the logical output length. Sites are original, packed and their scratch
 * equivalents. The commit unit is programmed last. */
typedef struct {
    uint32_t magic, oldEnd, q, n, crc;
    DwnPart part[2];
    uint32_t sites[4];
    uint16_t sample;
    uint32_t checksum;
    uint16_t commit;
} __attribute__((packed, aligned(2))) DwnRecord;

_Static_assert(sizeof(DwnRecord) == 80 && sizeof(DwnConfig) == 64, "Dwn4 ABI");
/* The old byte extent is always even. Protect the pre-move decision with
 * the descriptor CRC so a reboot never infers it from a repaired catalog. */
#define DWN_KEEP_RAM 1u
#define DWN_INSTALL 0x8000u
/* Scratch-only retirement. sites[0] saves the sector's first four bytes
 * so an uncommitted copy cannot extend a full native applet chain. */
#define DWN_RECYCLE 0xffffu
/* Last 80 bytes of the 2 KiB workspace, immediately below worker code.
 * Only a repair descriptor may authorize this optional RAM continuation. */
#define DWN_NEXT(top) ((DwnRecord*)(uintptr_t)((top) - 0x2000 - sizeof(DwnRecord)))
#define DWN_MAGIC 0x44776e34u
#define DWN_ID 0xa1f1
#endif
