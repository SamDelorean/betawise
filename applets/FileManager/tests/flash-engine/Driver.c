#include "FlashEngine.h"
#include "FlashCatalog.h"
#include "FirmwareDiscovery.h"
#include "os3k_applet_internal.h"

uint8_t UsbFilesMemoryByte(uint32_t address) {
    return *(volatile uint8_t*)(uintptr_t)address;
}

#include <stddef.h>

void* memcpy(void* output, const void* input, size_t length) {
    unsigned char* d = output;
    const unsigned char* s = input;
    while(length--) {
        *d++ = *s++;
    }
    return output;
}

void* memset(void* output, int value, size_t length) {
    unsigned char* d = output;
    while(length--) {
        *d++ = value;
    }
    return output;
}

#define MAIL ((volatile uint32_t*)0x1f280)
#define BYTE(a) (*(volatile uint8_t*)(uintptr_t)(a))
#define WORD(a) (*(volatile uint16_t*)(uintptr_t)(a))
#ifdef NEO
#define TARGET 0x7f0000u
#define LENGTH 0x10000u
#define SOURCE 0x40000u
#define RAMEND 0x80000u
#else
#define TARGET 0x4a0000u
#define LENGTH 0x20000u
#define SOURCE 0x8000u
#define RAMEND 0x40000u
#endif
#ifdef NEO
#define LOW_STACK "0x7da00"
#else
#define LOW_STACK "0x3da00"
#endif
int32_t DeepStack(const FlashDevice*, FlashCommand*);
__asm__(".section .text.DeepStack,\"ax\"\n.balign 2\n.globl DeepStack\n.type "
        "DeepStack,@function\nDeepStack:\n"
        "move.w #0x2700,%sr\nmove.l %a2,-(%sp)\nmovea.l %sp,%a2\n"
        "movea.l 8(%a2),%a0\nmovea.l 12(%a2),%a1\nmovea.l #" LOW_STACK ",%sp\n"
        "move.l %a1,-(%sp)\nmove.l %a0,-(%sp)\nbsr.w FlashEngineRun\n"
        "movea.l %a2,%sp\nmovea.l (%sp)+,%a2\nrts\n.text\n");

static int Run(const FlashDevice* d, unsigned op, uint32_t address, uint32_t source,
               uint32_t length, uint32_t polls) {
    FlashCommand* c = (FlashCommand*)0x1f200;
    c->operation = op;
    c->address = address;
    c->source = source;
    c->length = length;
    c->polls = polls;
    c->reserved = 0;
    return FlashEngineRun(d, c);
}

#define CHECK(condition, code)                                                                     \
    do {                                                                                           \
        if(!(condition)) {                                                                         \
            MAIL[1] = code;                                                                        \
            goto Done;                                                                             \
        }                                                                                          \
    } while(0)

__attribute__((section(".entry"))) void Driver(void) {
    FlashDevice d = {0};
    d.base = 0x400000;
    d.ownedBegin = TARGET;
    d.ownedEnd = TARGET + LENGTH;
    d.ramEnd = RAMEND;
    d.commandMask = 0xff;
    d.regionCount = 4;
#ifdef NEO
    d.capacity = 0x400000;
    d.family = FLASH_ENGINE_AMD;
    d.width = 2;
    d.unlock1 = 0xaaa;
    d.unlock2 = 0x554;
    d.regionCount = 2;
    d.regions[0] = (FlashRegion){0, 8, 0x2000};
    d.regions[1] = (FlashRegion){0x10000, 63, 0x10000};
#else
    d.capacity = 0x100000;
    d.family = FLASH_ENGINE_INTEL;
    d.width = 1;
    d.regions[0] = (FlashRegion){0, 1, 0x4000};
    d.regions[1] = (FlashRegion){0x4000, 2, 0x2000};
    d.regions[2] = (FlashRegion){0x8000, 1, 0x18000};
    d.regions[3] = (FlashRegion){0x20000, 7, 0x20000};
#endif
    FlashCommand* command = (FlashCommand*)0x1f200;
    uint16_t sr, csa = WORD(0xfffff110u);
    __asm__ volatile("move.w %%sr,%0" : "=d"(sr));
    MAIL[1] = 0;
    MAIL[0] = 1;
    CHECK(!FlashEngineValidate(&d), 1);
    FlashIdentity identity;
    CHECK(!FlashCatalogProbe(d.width == 1 ? 1 : 2, &identity), 20);
    CHECK(identity.device.capacity == d.capacity && identity.device.family == d.family &&
              identity.device.width == d.width &&
              identity.device.ownedBegin == identity.device.ownedEnd,
          21);
    for(uint32_t a = d.base; a < d.base + d.capacity;) {
        FlashSector x, y;
        CHECK(!FlashEngineSector(&d, a, &x) && !FlashEngineSector(&identity.device, a, &y) &&
                  x.begin == y.begin && x.end == y.end,
              22);
        a = x.end;
    }
    FirmwareLayout firmware;
    CHECK(FirmwareDiscover(&identity.device, (uintptr_t)_OS3K_AppletDirectory(), &firmware), 23);
    CHECK(firmware.applets.begin ==
#ifdef NEO
                  0x470000 &&
              firmware.ramInit == 0x35f8 && firmware.hookOperand == 0x401440
#else
                  0x408000 &&
              firmware.ramInit == 0x3568 && firmware.hookOperand == 0x400bda
#endif
          ,
          24);
    CHECK(!Run(&d, FLASH_ENGINE_IDENTIFY, 0, 0, 0, 100000), 2);
#ifdef NEO
    CHECK(command->manufacturer == 0x20 && command->device == 0x2257, 3);
#else
    CHECK(command->manufacturer == 0x89 && command->device == 0x99, 3);
#endif
    for(unsigned i = 0; i < 260; ++i) {
        BYTE(SOURCE + i) = (i * 13) & 127;
    }
    CHECK(!Run(&d, FLASH_ENGINE_PROGRAM, TARGET + 1, SOURCE + 1, 257, 1000000), 4);
    CHECK(command->completed == 257 && BYTE(TARGET) == 255 && BYTE(TARGET + 258) == 255, 5);
    for(unsigned i = 1; i < 258; ++i) {
        CHECK(BYTE(TARGET + i) == BYTE(SOURCE + i), 6);
    }
    MAIL[0] = 2;
    CHECK(!Run(&d, FLASH_ENGINE_PROGRAM, TARGET + 1, SOURCE + 1, 257, 1000000), 7);
    BYTE(SOURCE + 10) = 255;
    BYTE(SOURCE) = 0;
    CHECK(Run(&d, FLASH_ENGINE_PROGRAM, TARGET, SOURCE, 20, 1000000) == FLASH_ENGINE_BITS, 8);
    CHECK(BYTE(TARGET) == 255, 9);
    CHECK(Run(&d, FLASH_ENGINE_PROGRAM, 0x400000, SOURCE, 1, 1) == FLASH_ENGINE_RANGE, 10);
    CHECK(Run(&d, FLASH_ENGINE_PROGRAM, TARGET + LENGTH - 1, SOURCE, 2, 1) == FLASH_ENGINE_RANGE,
          11);
    CHECK(Run(&d, FLASH_ENGINE_PROGRAM, TARGET, 0x400000, 1, 1) == FLASH_ENGINE_RANGE, 12);
    CHECK(Run(&d, FLASH_ENGINE_ERASE, TARGET + 1, 0, LENGTH, 1) == FLASH_ENGINE_RANGE, 13);
    CHECK(Run(&d, FLASH_ENGINE_ERASE, TARGET, 0, LENGTH - 2, 1) == FLASH_ENGINE_RANGE, 14);
    MAIL[0] = 3;
    CHECK(!Run(&d, FLASH_ENGINE_ERASE, TARGET, 0, LENGTH, 10000000), 15);
    CHECK(command->completed == LENGTH, 16);
    for(uint32_t i = 0; i < LENGTH; ++i) {
        CHECK(BYTE(TARGET + i) == 255, 17);
    }
    /* Enter with only a small stack margin. The outer guard must refuse
     * before allocating/copying the worker into native file RAM. */
    command->operation = FLASH_ENGINE_IDENTIFY;
    command->reserved = 0;
    {
        int32_t result = DeepStack(&d, command);
        __asm__ volatile("move.w %0,%%sr" ::"d"(sr) : "cc", "memory");
        CHECK(result == FLASH_ENGINE_RANGE, 25);
    }
    CHECK(WORD(0xfffff110u) == csa, 18);
    {
        uint16_t after;
        __asm__ volatile("move.w %%sr,%0" : "=d"(after));
        CHECK((after & 0xffe0) == (sr & 0xffe0), 19);
    }
Done:
    MAIL[0] = 4;
    for(;;) {
        __asm__ volatile("nop");
    }
}
