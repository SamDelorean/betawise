#ifndef FILE_MANAGER_RECOVERY_H
#define FILE_MANAGER_RECOVERY_H
#include "FlashEngine.h"
/* Private, big-endian on-flash ABI. All wire fields are 32-bit. Retained-RAM
 * addresses are validated before use.
 * Two journal banks alternate. Never erase the newest committed bank until
 * its transaction is complete and a successor bank has been committed. */
#define RECOVERY_MAGIC 0x46524A32u
#define RECOVERY_COMMIT 0x434F4D54u
#define RECOVERY_MAX_STEPS 64u
#define RECOVERY_MAX_PARTS 512u
#define RECOVERY_BOOT_PREFIX_BYTES 172u
#define RECOVERY_ACK 0x7fffffffu
#define RECOVERY_RETIRING 0x3fffffffu

typedef struct {
    uint32_t magic, version, generation, bytes, checksum, commit, done, handoff;
    uint32_t base, capacity, ownedBegin, ownedEnd, ramEnd;
    uint32_t family, width, commandMask, unlock1, unlock2, regionCount;
    FlashRegion regions[4];
    uint32_t scratch, scratchEnd, bank0, bank1, bankSize;
    uint32_t stepCount, partCount, stepOffset, partOffset;
    uint32_t capsuleOffset, capsuleLength, capsuleChecksum;
    uint32_t previousStartup, managerId;
    uint32_t catalogOffset, catalogCount, ramDirectory, ramInit, ramProgress, ramFullInit,
        ramStartup;
    uint32_t planChecksum, planVersion;
} RecoveryImage;

typedef struct {
    uint32_t address, id, ram, flags;
} RecoveryCatalog;

typedef struct {
    uint32_t target, length, checksum, first, count, prepared, applied;
} RecoveryStep;

typedef struct {
    uint32_t source, offset, length;
} RecoveryPart;

#define RECOVERY_EXTRA_MAGIC 0x46585031u

enum {
    RECOVERY_ACTION_NONE = 0,
    RECOVERY_ACTION_BACKUP = 1,
    RECOVERY_ACTION_ARCHIVE = 2,
    RECOVERY_ACTION_INSTALL = 3
};

/* Plan-version one extension, after the catalog. The immutable loader's
 * envelope ABI is unchanged; only its replaceable capsule interprets this. */
typedef struct {
    uint32_t magic, bytes, mirrorOffset, mirrorCount, metadataEnd;
    uint32_t action, owner, file, extent, checksum, semantic, serial, originalStartup;
} RecoveryExtra;

typedef struct {
    uint32_t address, id;
} RecoveryMirror;

enum { RECOVERY_INVALID = -20, RECOVERY_DEPENDENCY = -21, RECOVERY_SOURCE = -22 };

uint32_t RecoveryCRC(const volatile void* bytes, uint32_t length);
uint32_t RecoveryImageCRC(const RecoveryImage* image);
uint32_t RecoveryEnvelopeCRC(const RecoveryImage* image);
/* Caller bounds the mapped journal bank before calling. Does not write. */
int32_t RecoveryValidate(const RecoveryImage* image, uint32_t address);
int32_t RecoveryValidateStaged(const RecoveryImage* image, uint32_t address);

/* Entire capsule must execute from RAM. Does not call ROM, SDK or A5 state.
 * Commits each scratch before target erase, and each target before scratch
 * reuse. Header/body publication and bank rollover are a separate layer. */
enum { RECOVERY_RESUME = 0, RECOVERY_HANDOFF = 1, RECOVERY_RETIRE = 2 };

int32_t RecoveryExecute(const RecoveryImage* image, uint32_t address, uint32_t operation);
#endif
