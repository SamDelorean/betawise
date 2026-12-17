#ifndef FILE_MANAGER_USB_FILES_H
#define FILE_MANAGER_USB_FILES_H
#include <stdint.h>
#include <stdbool.h>
#include "UsbLayout.h"
void UsbFilesBind(const UsbLayout* layout);
const UsbLayout* UsbFilesLayout(void);
#define ASFS_APPS 32u
struct UsbFilesName {
    uint32_t address;
    uint8_t length, literal;
};
struct UsbFilesFolder {
    struct UsbFilesName name;
    uint32_t table;
    uint16_t count, app_id;
    uint8_t present;
};
struct UsbFilesFile {
    struct UsbFilesName name;
    uint32_t address, length, capacity, flags;
    uint16_t id, tag;
};
/* Returns 0 on success, negative on malformed native metadata. No OS calls,
 * writes, allocation, opening files, or changes to folder/current position. */
int UsbFilesFolder(uint16_t app, struct UsbFilesFolder* out);
int UsbFilesFile(uint16_t app, uint16_t index, struct UsbFilesFile* out);
/* Unfiltered records for collision checks, including protected files. */
/* Validated global clipboard descriptor, separate from ordinary folders. */
bool UsbFilesRamTail(uint32_t* used, uint32_t* limit, uint32_t* slot);
bool UsbFilesClipboard(uint32_t* entry);
int UsbFilesRawCount(uint16_t app, uint16_t* count);
int UsbFilesRawFile(uint16_t app, uint16_t index, struct UsbFilesFile* out, char password[7]);
uint8_t UsbFilesNameByte(const struct UsbFilesName* name, uint16_t index);
int UsbFilesBytes(uint32_t address, uint8_t* destination, uint16_t count);
uint32_t UsbFilesMetadataHash(void);
/* Keep each target read byte-wide even on odd addresses. Sharing the
 * definition lets GCC fold address offsets and avoid calls per byte. */
#if defined(__m68k__) && !defined(ASFS_HOST)
static inline uint8_t UsbFilesMemoryByte(uint32_t address) {
    return *(const volatile uint8_t*)(uintptr_t)address;
}
#else
uint8_t UsbFilesMemoryByte(uint32_t address);
#endif
uint32_t UsbFilesTotalSpace(void);
uint32_t UsbFilesFreeSlots(void);
#endif
