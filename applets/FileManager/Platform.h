#ifndef FILE_MANAGER_PLATFORM_H
#define FILE_MANAGER_PLATFORM_H

/* SYS_INT_GET_HW_LEVEL values. Host-only geometry and parser tests
 * may exercise both families in the same process. Never infer the flash command
 * set or the Neo USB controller from the device family. */
#ifndef FM_HARDWARE
#define FM_HARDWARE 0
#endif
#if FM_HARDWARE < 0 || FM_HARDWARE > 2
#error Unsupported File Manager hardware
#endif
/* Family builds bind the RAM limit and bus width together. */
#define FM_RAM_END (FM_HARDWARE == 1 ? 0x40000u : FM_HARDWARE == 2 ? 0x80000u : 0u)
#define FM_BUS_WIDTH (FM_HARDWARE == 1 ? 1 : FM_HARDWARE == 2 ? 2 : 0)
#define FM_SUPPORTS(hw) (FM_HARDWARE ? (hw) == FM_HARDWARE : ((hw) == 1 || (hw) == 2))
#define FM_NEO_RAM(end) (FM_HARDWARE ? FM_HARDWARE == 2 : (end) == 0x80000)

#endif
