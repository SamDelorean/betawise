#include "BootstrapInstall.h"
#include "FlashCatalog.h"
#include "os3k_power.h"
#include "os3k_applet_internal.h"
#include <stddef.h>

void* memcpy(void* output, const void* input, size_t n) {
    uint8_t* d = output;
    const uint8_t* s = input;
    while(n--) {
        *d++ = *s++;
    }
    return output;
}

void* memset(void* output, int v, size_t n) {
    uint8_t* d = output;
    while(n--) {
        *d++ = v;
    }
    return output;
}

uint8_t UsbFilesMemoryByte(uint32_t a) {
    return *(volatile uint8_t*)(uintptr_t)a;
}

#define MAIL ((volatile uint32_t*)0x1f280)
#define CHECK(c, n)                                                                                \
    do {                                                                                           \
        if(!(c)) {                                                                                 \
            MAIL[1] = n;                                                                           \
            goto Done;                                                                             \
        }                                                                                          \
    } while(0)

__attribute__((section(".entry"))) void Driver(void) {
    FlashIdentity identity;
    FirmwareLayout f, again;
    BootstrapWorkspace w;
    BootstrapTrailer t;
    DwnConfig c;
    MAIL[0] = 1;
    MAIL[1] = 0;
    CHECK(!FlashCatalogProbe(
#ifdef NEO
              2,
#else
              1,
#endif
              &identity),
          1);
    CHECK(FirmwareDiscover(&identity.device, (uintptr_t)_OS3K_AppletDirectory(), &f), 2);
    uint32_t append;
    CHECK(AppletWalkTail(&f.applets, &append), 3);
    CHECK(BootstrapWorkspaceFind(&identity.device, &f, append, &w), 4);
    MAIL[2] = f.bootstrap;
    MAIL[3] = f.hookOperand;
    MAIL[4] = f.trampoline;
    MAIL[5] = f.smallEnd;
    MAIL[0] = 2;
    {
        bool automatic = IsAutoPowerOffEnabled();
        int32_t status = BootstrapInstall(&identity.device, &f, &w);
        MAIL[6] = status;
        CHECK(IsAutoPowerOffEnabled() == automatic, 10);
        CHECK(!status, 5);
    }
    CHECK(BootstrapInstalled(f.smallEnd, identity.device.base + identity.device.capacity,
                             identity.device.ramEnd, &t, &c),
          6);
    CHECK(BootstrapRelease(&t) == BOOTSTRAP_RELEASE, 11);
    CHECK(FirmwareDiscover(&identity.device, f.directory, &again), 7);
    CHECK(again.original == f.original && again.hookOperand == f.hookOperand &&
              again.bootstrap == f.bootstrap,
          8);
    CHECK(!BootstrapInstall(&identity.device, &again, &w), 9);
    MAIL[0] = 3;
Done:
    MAIL[0] = 4;
    for(;;) {
        __asm__ volatile("nop");
    }
}
