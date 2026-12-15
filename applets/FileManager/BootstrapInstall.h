#ifndef FILE_MANAGER_BOOTSTRAP_INSTALL_H
#define FILE_MANAGER_BOOTSTRAP_INSTALL_H
#include "FirmwareDiscovery.h"
#include "RecoveryBootstrap.h"
#define BOOTSTRAP_TRAILER_MAGIC 0x464d4254u
#define BOOTSTRAP_TRAILER_BYTES 32u
#define BOOTSTRAP_TEMPLATE_BYTES 1352u
#define BOOTSTRAP_JUMP_OFFSET 0x502u

/* Independently CRC-protected identification survives FileManager upgrades.
 * It is not a mutable journal and is programmed before the hook operand. */
typedef struct {
    uint32_t magic, version, bytes, entry, config, trampoline, codeCRC, checksum;
} BootstrapTrailer;

typedef struct {
    uint32_t bank0, bank1, scratch, end, unit;
} BootstrapWorkspace;

uint32_t BootstrapCRC(const volatile void* data, uint32_t bytes);
bool BootstrapReceipt(uint32_t smallEnd, BootstrapTrailer* trailer);
bool BootstrapInstalled(uint32_t smallEnd, uint32_t flashEnd, uint32_t ramEnd,
                        BootstrapTrailer* trailer, RecoveryBootstrapConfig* config);
/* Does not reserve anything until the user explicitly accepts provisioning.
 * Refuses nonempty bytes and existing chain overlap; never erases SmallROM. */
bool BootstrapWorkspaceFind(const FlashDevice* device, const FirmwareLayout* firmware,
                            uint32_t append, BootstrapWorkspace* workspace);
/* Private prototype. Caller must stop USB/caches and obtain explicit consent.
 * A torn hook activation may require the native manual vendor recovery path. */
int32_t BootstrapInstall(const FlashDevice* device, const FirmwareLayout* firmware,
                         const BootstrapWorkspace* workspace);
#endif
