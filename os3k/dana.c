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

#define DANA_TRAP_VECTOR    ((const uint32_t * const *)0xA0)  /* trap #8 */
#define DANA_SIGNATURE      0x44414E41UL                       /* 'DANA' */

/* OS3K Dana places { 'DANA', interface version } just before its handler.
 * A NEO leaves trap #8 at its default exception handler, which never has it. */
bool DanaIsPresent(void) {
    const uint32_t *handler = *DANA_TRAP_VECTOR;
    uint32_t address = (uint32_t)handler;

    if((address & 1) || address < 0x400) {
        return false;
    }
    return handler[-2] == DANA_SIGNATURE && handler[-1] >= 1;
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
