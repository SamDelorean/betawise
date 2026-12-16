#ifndef FILE_MANAGER_APPLET_INSTALL_H
#define FILE_MANAGER_APPLET_INSTALL_H
#include "ArchiveService.h"
#define APPLET_USB_STORAGE 0x30001u
#define APPLET_USB_HANDLE 0x40000000u

enum {
    APPLET_INSTALL_INVALID = -90,
    APPLET_INSTALL_BUSY = -91,
    APPLET_INSTALL_SLOTS = -92,
    APPLET_INSTALL_RAM = -93
};

typedef struct {
    uint32_t address, size, ram;
    uint16_t id;
    char name[52];
} AppletObject;

void AppletInstallForget(void);
int32_t AppletInstallEnable(bool enable);
bool AppletInstallEnabled(void);
bool AppletInstallPending(void);
int32_t AppletInstallLastError(void);
bool AppletInstallProgress(uint32_t* done, uint32_t* total);
bool AppletInstallNeedsCompact(void);
uint32_t AppletInstallCount(void);
uint32_t AppletInstallHandle(uint32_t ordinal);
bool AppletInstallObject(uint32_t handle, AppletObject* object);
uint8_t AppletInstallByte(uint32_t address, uint32_t offset);
uint32_t AppletInstallCapacity(void);
uint32_t AppletInstallAvailable(void);
int32_t AppletInstallBegin(uint32_t size, uint32_t* handle);
int32_t AppletInstallWrite(const uint8_t* bytes, uint32_t count);
int32_t AppletInstallFinish(void);
void AppletInstallAbort(void);
/* Call before ordinary UI/USB on focus; validates/finalizes a completed
 * install, or enters the bootstrap for a committed unacknowledged plan. */
int32_t AppletInstallRecover(void);
void AppletInstallRestart(void) __attribute__((noreturn));
#endif
