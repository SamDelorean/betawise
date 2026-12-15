#ifndef FILE_MANAGER_RECOVERY_DISPLAY_H
#define FILE_MANAGER_RECOVERY_DISPLAY_H
#include <stdint.h>
#include <stdbool.h>
/* Private RAM display, called only with NOR in read-array mode. */
void RecoveryDisplay(uint32_t ramEnd, uint32_t done, uint32_t total, bool initialize);
#endif
