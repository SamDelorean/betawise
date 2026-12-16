#ifndef FILE_MANAGER_FIRMWARE_DISCOVERY_H
#define FILE_MANAGER_FIRMWARE_DISCOVERY_H
#include "AppletWalk.h"
#include "FlashEngine.h"

/* Read-only structural discovery. No address in this result grants ownership. */
typedef struct {
    AppletLayout applets;
    uint32_t system, codeBegin, codeEnd, directory;
    uint32_t smallEnd, hookOperand, original, trampoline, bootstrap;
    uint32_t ramEnd, ramInit, ramFullInit, ramProgress, ramStartup, ramIds;
} FirmwareLayout;

/* directory is obtained from the native AppletFindById adapter. */
bool FirmwareDiscover(const FlashDevice* flash, uint32_t directory, FirmwareLayout* out);
#endif
