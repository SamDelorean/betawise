#include "Protocol.h"
#define BYTE(a) (*(volatile U8*)(a))
#define WORD(a) (*(volatile U16*)(a))
#define PROGRESS(n) (*(volatile U32*)OBSERVER = (n))

static void Array(void) {
#ifdef NEO
    WORD(0x400000) = 0xF0;
#else
    BYTE(0x400000) = 0xFF;
#endif
}
#ifdef NEO
static void Unlock(void) {
    WORD(0x400AAA) = 0xAA;
    WORD(0x400554) = 0x55;
}
#endif
static U32 Ready(U32 address, U16 expected) {
    /* Bounded prototype polling. Never return through flash until Array(). */
    for(U32 budget = 0; budget < 0x1000000; ++budget) {
#ifdef NEO
        if(WORD(address) == expected) {
            return 0;
        }
#else
        (void)address;
        (void)expected;
        U8 status = BYTE(0x400000);
        if(status & 0x80) {
            return status & 0x7E;
        }
#endif
    }
    PROGRESS(0x5243FFFE);
    for(;;) {
        __asm__ volatile("nop");
    }
}

static U32 Erase(void) {
#ifdef NEO
    Unlock();
    WORD(0x400AAA) = 0x80;
    Unlock();
    WORD(TARGET) = 0x30;
#else
    BYTE(0x400000) = 0x50;
    BYTE(TARGET) = 0x20;
    BYTE(TARGET) = 0xD0;
    BYTE(0x400000) = 0x70;
#endif
    U32 status = Ready(TARGET, 0xFFFF);
    Array();
    if(status) {
        return status;
    }
    for(U32 i = 0; i < LENGTH; ++i) {
        if(BYTE(TARGET + i) != 0xFF) {
            return 1;
        }
    }
    return 0;
}

static U32 Program(U32 address, U16 value) {
#ifdef NEO
    if(WORD(address) == value) {
        return 0;
    }
    Unlock();
    WORD(0x400AAA) = 0xA0;
    WORD(address) = value;
#else
    if(BYTE(address) == (U8)value) {
        return 0;
    }
    BYTE(0x400000) = 0x50;
    BYTE(address) = 0x40;
    BYTE(address) = (U8)value;
    BYTE(0x400000) = 0x70;
#endif
    U32 status = Ready(address, value);
    Array();
    if(status) {
        return status;
    }
#ifdef NEO
    return WORD(address) != value;
#else
    return BYTE(address) != (U8)value;
#endif
}

__attribute__((section(".entry"))) U32 RecoveryEntry(void) {
    const volatile Transaction* t = (const volatile Transaction*)JOURNAL;
    U16 csa = WORD(0xFFFFF110);
    WORD(0xFFFFF110) = csa & 0x7FFF;
    PROGRESS(0x52430001);
    U32 status = 0;
    /* Restart is idempotent: if target is already complete, avoid another
     * erase. Otherwise the durable scratch remains the source of truth. */
    if(Checksum((const volatile U8*)TARGET, LENGTH) != t->payloadCrc) {
        PROGRESS(0x52430002);
        status = Erase();
        if(!status) {
            PROGRESS(0x52430003);
            for(U32 i = 0; i < LENGTH && !status;) {
#ifdef NEO
                U16 value = WORD(SCRATCH + i);
                status = Program(TARGET + i, value);
                i += 2;
#else
                U16 value = BYTE(SCRATCH + i);
                status = Program(TARGET + i, value);
                ++i;
#endif
                *(volatile U32*)(OBSERVER + 4) = i;
            }
        }
    }
    if(!status && Checksum((const volatile U8*)TARGET, LENGTH) != t->payloadCrc) {
        status = 1;
    }
    if(!status) {
        PROGRESS(0x52430004);
        for(U32 i = 0; i < 4 && !status;) {
            status = Program(JOURNAL + 44 + i, 0);
#ifdef NEO
            i += 2;
#else
            ++i;
#endif
        }
    }
    Array();
    WORD(0xFFFFF110) = csa;
    PROGRESS(status ? 0x5243FFFF : 0x52430005);
    return status;
}
