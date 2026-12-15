#ifndef FILE_MANAGER_RECOVERY_BOOTSTRAP_H
#define FILE_MANAGER_RECOVERY_BOOTSTRAP_H
#include "Recovery.h"
#define RECOVERY_BOOTSTRAP_MAGIC 0x464d4230u

/* Patched once after structural discovery, then covered by its own CRC.
 * No ROM-version address table is embedded in the immutable bootstrap. */
typedef struct {
    uint32_t magic, version, original, bank0, bank1, bankSize;
    uint32_t ramEntry, ramEnd, observer, flashEnd, checksum;
} RecoveryBootstrapConfig;

uint32_t RecoveryBootstrapCheck(const RecoveryBootstrapConfig* config);
#endif
