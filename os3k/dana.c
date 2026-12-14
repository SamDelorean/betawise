#include "dana.h"

/*
 * OS3K Dana hardware services: see dana.h and docs/dana-sd-services.md.
 *
 * Raw entries mirror DEFINE_SYSCALL in syscall.c: one section per service so
 * --gc-sections keeps only what an applet uses. The caller's arguments stay on
 * the stack exactly as for an A-line call; d0 selects the service.
 */
#define DEFINE_DANACALL(index, name) \
    asm(".section .text." #name); \
    asm(".global " #name); \
    asm(#name ": moveq #" #index ",%d0"); \
    asm("    trap #8"); \
    asm("    rts"); \
    asm(".text");

DEFINE_DANACALL(0, _Dana_ApiVersion);
DEFINE_DANACALL(1, _Dana_SdMount);
DEFINE_DANACALL(2, _Dana_SdUnmount);
DEFINE_DANACALL(3, _Dana_SdList);
DEFINE_DANACALL(4, _Dana_SdRead);
DEFINE_DANACALL(5, _Dana_SdMakeDir);
DEFINE_DANACALL(6, _Dana_SdDelete);
DEFINE_DANACALL(7, _Dana_SdCreate);
DEFINE_DANACALL(8, _Dana_SdWrite);
DEFINE_DANACALL(9, _Dana_SdClose);
DEFINE_DANACALL(10, _Dana_LcdSize);
DEFINE_DANACALL(11, _Dana_LcdScroll);
DEFINE_DANACALL(12, _Dana_LcdInvert);

#define DANA_TRAP_VECTOR    ((const uint32_t * const *)0xA0)  /* trap #8 */
#define DANA_SIGNATURE      0x44414E41UL                       /* 'DANA' */

/* OS3K Dana places { 'DANA', interface version } just before its handler.
 * A NEO leaves trap #8 at its default exception handler, which never has it. */
static uint32_t DanaInterfaceVersion(void) {
    const uint32_t *handler = *DANA_TRAP_VECTOR;
    uint32_t address = (uint32_t)handler;

    if((address & 1) || address < 0x400 || handler[-2] != DANA_SIGNATURE) {
        return 0;
    }
    return handler[-1];
}

bool DanaIsPresent(void) {
    return DanaInterfaceVersion() >= 1;
}

int32_t DanaApiVersion(void) {
    return DanaIsPresent() ? _Dana_ApiVersion() : DANA_E_NOT_DANA;
}

int32_t DanaSdMount(void) {
    return DanaIsPresent() ? _Dana_SdMount() : DANA_E_NOT_DANA;
}

int32_t DanaSdUnmount(void) {
    return DanaIsPresent() ? _Dana_SdUnmount() : DANA_E_NOT_DANA;
}

int32_t DanaSdList(const char *folder, DanaFileInfo_t *entries, uint16_t max) {
    return DanaIsPresent() ? _Dana_SdList(folder, entries, max) : DANA_E_NOT_DANA;
}

int32_t DanaSdRead(const DanaFileInfo_t *file, uint32_t offset, void *buffer, uint32_t len) {
    return DanaIsPresent() ? _Dana_SdRead(file, offset, buffer, len) : DANA_E_NOT_DANA;
}

/* Version 2 services: also refused (without trapping) by a version 1 layer. */
int32_t DanaSdMakeDir(const char *name) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdMakeDir(name) : DANA_E_NOT_DANA;
}

int32_t DanaSdDelete(const char *folder, const char *name) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdDelete(folder, name) : DANA_E_NOT_DANA;
}

int32_t DanaSdCreate(const char *folder, const char *name) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdCreate(folder, name) : DANA_E_NOT_DANA;
}

int32_t DanaSdWrite(int32_t handle, const void *buffer, uint32_t len) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdWrite(handle, buffer, len) : DANA_E_NOT_DANA;
}

int32_t DanaSdClose(int32_t handle) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdClose(handle) : DANA_E_NOT_DANA;
}

/* Version 3 services. */
int32_t DanaLcdGetSize(uint16_t *width, uint16_t *height) {
    int32_t size;

    if(DanaInterfaceVersion() < 3) {
        return DANA_E_NOT_DANA;
    }
    if(!width || !height) {
        return DANA_E_ARG;
    }
    size = _Dana_LcdSize();
    *width = (uint16_t)((uint32_t)size >> 16);
    *height = (uint16_t)size;
    return 0;
}

int32_t DanaLcdScroll(int16_t rows) {
    return DanaInterfaceVersion() >= 3 ? _Dana_LcdScroll(rows) : DANA_E_NOT_DANA;
}

int32_t DanaLcdInvert(bool on) {
    return DanaInterfaceVersion() >= 3 ? _Dana_LcdInvert(on ? 1 : 0) : DANA_E_NOT_DANA;
}
