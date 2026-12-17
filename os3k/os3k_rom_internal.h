#ifndef OS3K_ROM_INTERNAL_H
#define OS3K_ROM_INTERNAL_H
#include <stdint.h>
#include <stdbool.h>

/* Read-only firmware inspection. Callers supply a known mapped, exclusive
 * main-code range. Never call a ROM operand obtained by inspection. */
typedef struct {
    uint32_t begin, end, table, mask;
} OS3K_RomTable;

bool _OS3K_RomDispatch(uint32_t begin, uint32_t end, OS3K_RomTable* out);
/* Takes a syscall index, not the encoded A-line instruction. Returns zero
 * for an absent entry, unsupported index or truncated instruction range. */
uint32_t _OS3K_RomTarget(const OS3K_RomTable* table, uint32_t index, uint32_t bytes);

typedef struct {
    uint32_t directory, folders, clipboardSlot;
} OS3K_FileGlobals;

/* The clipboard slot contains a pointer to the 72-byte FileInfo_t, not
 * its backing buffer. Confirm directory membership via AppletFindById
 * and check the independent native initializer before mutating state. */
bool _OS3K_FileGlobals(const OS3K_RomTable* table, uint32_t ramEnd, OS3K_FileGlobals* out);
#endif
