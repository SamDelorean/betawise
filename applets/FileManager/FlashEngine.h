#ifndef FILE_MANAGER_FLASH_ENGINE_H
#define FILE_MANAGER_FLASH_ENGINE_H
#include <stdint.h>
#include <stddef.h>

/* Private FileManager ABI. Geometry and an explicit ownership capability are
 * supplied by the caller; an erased area is never proof of ownership. */
enum { FLASH_ENGINE_INTEL = 1, FLASH_ENGINE_AMD = 2 };

enum {
    FLASH_ENGINE_IDENTIFY = 0,
    FLASH_ENGINE_PROGRAM = 1,
    FLASH_ENGINE_ERASE = 2,
    FLASH_ENGINE_QUERY = 3
};

enum {
    FLASH_ENGINE_OK = 0,
    FLASH_ENGINE_RANGE = -1,
    FLASH_ENGINE_BITS = -2,
    FLASH_ENGINE_DEVICE = -3,
    FLASH_ENGINE_VERIFY = -4,
    FLASH_ENGINE_LATE = -5
};

typedef struct {
    uint32_t offset, count, size;
} FlashRegion;

typedef struct {
    uint32_t base, capacity, ownedBegin, ownedEnd, ramEnd;
    uint32_t unlock1, unlock2;
    uint16_t commandMask; /* 00FF for x16 low lane, FFFF for paired x8. */
    uint8_t family, width, regionCount, reserved;
    FlashRegion regions[4];
} FlashDevice;

typedef struct {
    uint32_t operation, base, address, source, length, polls, completed;
    uint32_t unlock1, unlock2;
    uint16_t commandMask, manufacturer, device, status;
    uint8_t family, width, late, reserved; /* ID offset multiplier / CFI address shift. */
} FlashCommand;

typedef char FlashCommandSizeCheck[sizeof(FlashCommand) == 48 ? 1 : -1];
typedef char FlashCommandOffsetCheck[offsetof(FlashCommand, family) == 44 ? 1 : -1];

typedef struct {
    uint32_t begin, end;
} FlashSector;

int32_t FlashEngineValidate(const FlashDevice* device);
int32_t FlashEngineSector(const FlashDevice* device, uint32_t address, FlashSector* sector);
/* No retained RAM. Worker and request use the active stack. Time budget is
 * soft: a still-busy device must stay in RAM even after the budget expires. */
int32_t FlashEngineRun(const FlashDevice* device, FlashCommand* command);
int32_t FlashEngineIdentify(const FlashDevice* device, uint16_t* manufacturer, uint16_t* part);
/* CFI output contains count big-endian words (high then low byte), even on
 * an eight-bit bus. Identification/query always reset both command families. */
int32_t FlashEngineQuery(const FlashDevice* device, uint8_t shift, void* words, uint32_t count,
                         uint16_t* lanes);
int32_t FlashEngineProgram(const FlashDevice* device, uint32_t address, const void* data,
                           uint32_t length, uint32_t polls, uint32_t* completed);
int32_t FlashEngineErase(const FlashDevice* device, uint32_t address, uint32_t polls);
#endif
