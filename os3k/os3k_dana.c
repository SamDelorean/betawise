#include "os3k_dana.h"

/* Raw entries mirror DEFINE_SYSCALL in syscall.c: one section per service so
 * --gc-sections keeps only what an applet uses. The caller's arguments stay
 * on the stack exactly as for an A-line call; d0 selects the service. */
#define DEFINE_DANACALL(index, name) \
    asm(".section .text." #name ",\"ax\""); \
    asm(".balign 2"); \
    asm(".global " #name); \
    asm(#name ": moveq #" #index ",%d0"); \
    asm("trap #8"); \
    asm("rts"); \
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
DEFINE_DANACALL(13, _Dana_TouchRead);
DEFINE_DANACALL(14, _Dana_ClockGet);
DEFINE_DANACALL(15, _Dana_ClockSet);
DEFINE_DANACALL(16, _Dana_TouchReadRaw);
DEFINE_DANACALL(17, _Dana_SettingsGet);
DEFINE_DANACALL(18, _Dana_SettingsSet);
DEFINE_DANACALL(19, _Dana_Backlight);
DEFINE_DANACALL(20, _Dana_Screen);

#define DANA_TRAP_VECTOR    ((const uint32_t* const*)0xA0)  /* trap #8 */
#define DANA_SIGNATURE      0x44414E41UL                     /* 'DANA' */

/* OS3K Dana places { 'DANA', interface version } just before its handler.
 * Other models leave trap #8 at a default handler, which never has it. */
static uint32_t DanaInterfaceVersion(void) {
    const uint32_t* handler = *DANA_TRAP_VECTOR;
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

int32_t DanaSdList(const char* folder, DanaFileInfo_t* entries, uint16_t max) {
    return DanaIsPresent() ? _Dana_SdList(folder, entries, max) : DANA_E_NOT_DANA;
}

int32_t DanaSdRead(const DanaFileInfo_t* file, uint32_t offset, void* buffer, uint32_t len) {
    return DanaIsPresent() ? _Dana_SdRead(file, offset, buffer, len) : DANA_E_NOT_DANA;
}

/* Version 2: also refused, without trapping, by an older layer. */
int32_t DanaSdMakeDir(const char* name) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdMakeDir(name) : DANA_E_NOT_DANA;
}

int32_t DanaSdDelete(const char* folder, const char* name) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdDelete(folder, name) : DANA_E_NOT_DANA;
}

int32_t DanaSdCreate(const char* folder, const char* name) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdCreate(folder, name) : DANA_E_NOT_DANA;
}

int32_t DanaSdWrite(int32_t handle, const void* buffer, uint32_t len) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdWrite(handle, buffer, len) : DANA_E_NOT_DANA;
}

int32_t DanaSdClose(int32_t handle) {
    return DanaInterfaceVersion() >= 2 ? _Dana_SdClose(handle) : DANA_E_NOT_DANA;
}

/* Version 3: display. */
int32_t DanaLcdGetSize(uint16_t* width, uint16_t* height) {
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

/* Version 4: touch screen, Dana settings and clock. */
int32_t DanaTouchRead(DanaTouch_t* touch) {
    if(DanaInterfaceVersion() < 4) {
        return DANA_E_NOT_DANA;
    }
    return touch ? _Dana_TouchRead(touch) : DANA_E_ARG;
}

int32_t DanaTouchReadRaw(DanaTouch_t* touch) {
    if(DanaInterfaceVersion() < 4) {
        return DANA_E_NOT_DANA;
    }
    return touch ? _Dana_TouchReadRaw(touch) : DANA_E_ARG;
}

int32_t DanaSettingsGet(DanaSettings_t* settings) {
    if(DanaInterfaceVersion() < 4) {
        return DANA_E_NOT_DANA;
    }
    return settings ? _Dana_SettingsGet(settings) : DANA_E_ARG;
}

int32_t DanaSettingsSet(const DanaSettings_t* settings) {
    if(DanaInterfaceVersion() < 4) {
        return DANA_E_NOT_DANA;
    }
    return settings ? _Dana_SettingsSet(settings) : DANA_E_ARG;
}

int32_t DanaClockGet(DanaDateTime_t* time) {
    if(DanaInterfaceVersion() < 4) {
        return DANA_E_NOT_DANA;
    }
    return time ? _Dana_ClockGet(time) : DANA_E_ARG;
}

int32_t DanaClockSet(const DanaDateTime_t* time) {
    if(DanaInterfaceVersion() < 4) {
        return DANA_E_NOT_DANA;
    }
    return time ? _Dana_ClockSet(time) : DANA_E_ARG;
}

/* Version 5: backlight. */
int32_t DanaBacklight(DanaBacklight_e request) {
    if(DanaInterfaceVersion() < 5) {
        return DANA_E_NOT_DANA;
    }
    return request <= DANA_BACKLIGHT_QUERY ? _Dana_Backlight(request) : DANA_E_ARG;
}

/* Version 6: standard screens. */
int32_t DanaScreenSet(DanaScreenMode_e mode) {
    return DanaInterfaceVersion() >= 6 ? _Dana_Screen(mode) : DANA_E_NOT_DANA;
}
