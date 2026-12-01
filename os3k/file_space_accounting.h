#ifndef _OS3K_FILE_SPACE_ACCOUNTING_H_
#define _OS3K_FILE_SPACE_ACCOUNTING_H_

#include <stdint.h>

/*
 * Reconstructed System 3 global/reclaimable file-storage accounting ABI.
 *
 * The original public/vendor symbols have not been recovered, so the neutral
 * A-line names are intentionally retained.
 */

/*
 * Returns a 32-bit storage/character count using System 3 allocator accounting,
 * including reclaimable 0x200-byte regions and the unallocated storage tail.
 */
uint32_t SYS_A1AC(void);

/*
 * Resolves file_id in the current namespace and returns max_size-current_size.
 * Resolution failure returns the negative resolver status (-1/-7). Read-only.
 */
uint32_t SYS_A1B0(uint16_t file_id);

/*
 * Ordinary 16-bit tokens return current_size. Selectors 0xFC..0xFF access
 * confirmed active/global accounting variants documented by the SDK notes.
 * Ordinary-token and 0xFC resolution failures preserve the resolver-provided
 * auxiliary result; callers must not assume that every failure returns zero.
 */
int32_t SYS_A1B4(uint16_t file_id_or_selector); /* betawise: FileQuerySize */

/*
 * Operates on the active descriptor. Non-negative values request a new size;
 * negative values select confirmed state-management commands.
 */
int32_t SYS_A1B8(int32_t size_or_command); /* betawise: FileSetCurrentLength */

/*
 * Resolves file_id in the current namespace and returns descriptor max_size.
 * Resolution failure returns the negative resolver status (-1/-7). Read-only.
 */
int32_t SYS_A1BC(uint16_t file_id); /* betawise: FileGetCapacity */

#endif
