#ifndef FILE_MANAGER_BOOTSTRAP_INSTALL_H
#define FILE_MANAGER_BOOTSTRAP_INSTALL_H
#include "FirmwareDiscovery.h"
#include "Dwn4.h"
/* Trailer version is the permanent gate ABI. Slot release changes only
 * when the installed loader needs replacement, independent of File Manager. */
#define BOOTSTRAP_GATE_ABI 4u
#ifndef BOOTSTRAP_RELEASE
#define BOOTSTRAP_RELEASE 1u
#endif
#define BOOTSTRAP_POWER_LOW (-101)
#define BOOTSTRAP_POWER_UNKNOWN (-102)
#define BOOTSTRAP_INCOMPATIBLE (-103)
#define BOOTSTRAP_EXHAUSTED (-104)
#define BOOTSTRAP_TRAILER_MAGIC 0x464d4254u
#define BOOTSTRAP_TRAILER_BYTES 32u
#define BOOTSTRAP_DISTANCE(ram) ((ram) == 0x80000 ? 1918u : 1282u)

/* Independently CRC-protected identification survives FileManager upgrades.
 * Program and verify the receipt before changing the vendor hook operand. */
typedef struct {
    uint32_t magic, version, bytes, entry, config, trampoline, configCRC, checksum;
} BootstrapTrailer;

typedef struct {
    uint32_t scratch, end, unit, first;
} BootstrapWorkspace;

int32_t BootstrapPowerCheck(void);
/* Call only after BootstrapInstalled validates the gate, selected slot and config. */
uint32_t BootstrapRelease(const BootstrapTrailer* trailer);
uint32_t BootstrapCRC(const volatile void* data, uint32_t bytes);
bool BootstrapReceipt(uint32_t smallEnd, BootstrapTrailer* trailer);
bool BootstrapInstalled(uint32_t smallEnd, uint32_t flashEnd, uint32_t ramEnd,
                        BootstrapTrailer* trailer, DwnConfig* config);
/* With a validated installed end, check that exact sector even when dirty. */
bool BootstrapWorkspaceLocate(const FlashDevice* device, const FirmwareLayout* firmware,
                              uint32_t append, uint32_t installedEnd, BootstrapWorkspace* workspace);
/* Does not reserve anything until the user explicitly accepts provisioning.
 * Refuses nonempty bytes and existing chain overlap; never erases SmallROM. */
bool BootstrapWorkspaceFind(const FlashDevice* device, const FirmwareLayout* firmware,
                            uint32_t append, BootstrapWorkspace* workspace);
/* Private prototype. Caller must stop USB/caches and obtain explicit consent.
 * A torn hook activation may require the native manual vendor recovery path. */
int32_t BootstrapInstall(const FlashDevice* device, const FirmwareLayout* firmware,
                         const BootstrapWorkspace* workspace);
#endif
