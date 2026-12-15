#ifndef FILE_MANAGER_FLASH_CATALOG_H
#define FILE_MANAGER_FLASH_CATALOG_H
#include "FlashEngine.h"

typedef struct {
    FlashDevice device;
    uint16_t manufacturer, part;
    uint8_t queried, queryShift;
} FlashIdentity;

enum { FLASH_CATALOG_ORIENTATION = -10 };

/* Query-only construction. Ownership remains empty until the caller validates
 * the firmware/applet boundaries and explicitly provisions its workspace. */
int32_t FlashCatalogLegacy(uint16_t manufacturer, uint16_t part, uint8_t width, uint8_t idShift,
                           uint32_t ramEnd, FlashIdentity* identity);
int32_t FlashCatalogCFI(const uint8_t* words, uint16_t count, uint8_t width, uint8_t queryShift,
                        uint16_t lanes, uint32_t ramEnd, FlashIdentity* identity);
int32_t FlashCatalogProbe(uint8_t hardware, FlashIdentity* identity);
#endif
