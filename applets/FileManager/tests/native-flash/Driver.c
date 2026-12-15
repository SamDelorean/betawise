/* Emulator-only, linked independently into fixture RAM. Never SDK/public ABI. */
#include "Protocol.h"
#include "Manifest.h"
#define MAIL ((volatile U32*)0x1F200u)
#define WORK 0x22000u
#define BYTE(a) (*(volatile U8*)(a))
#define WORD(a) (*(volatile U16*)(a))
#ifdef NEO
#define SOURCE 0x40000u
#define SOURCE_END 0x50000u
#define PROGRAM 0x412D1Au
#define ERASE 0x412D78u
#define COOKIE 0x892u
#else
#define SOURCE 0x4000u
#define SOURCE_END 0x1C000u
#define PROGRAM 0x4C2B06u
#define ERASE 0x4C2B5Cu
#define COOKIE 0x86Eu
#endif
static U32 Program(U32 address, const void* source, U32 length, U32 authorize) {
    *(volatile U32*)COOKIE = authorize ? 0xDEADF00Du : 0;
    U32 result = ((U32(*)(U32, U32, U32, U32))PROGRAM)(WORK, address, (U32)source, length);
    *(volatile U32*)COOKIE = 0;
    MAIL[4] = result;
    if(!result) {
        for(U32 i = 0; i < length; ++i) {
            if(BYTE(address + i) != ((const U8*)source)[i]) {
                result = 0xE007;
                break;
            }
        }
    }
    if(result) {
        MAIL[14] = MAIL[4];
    }
    return result;
}

static U32 Erase(U32 address, U32* begin, U32* end) {
    *(volatile U32*)COOKIE = 0xDEADF00Du;
    U32 result = ((U32(*)(U32, U32, U32*, U32*))ERASE)(WORK, address, begin, end);
    *(volatile U32*)COOKIE = 0;
    MAIL[4] = result;
    return result;
}

static U32 Restore(void) {
    MAIL[6] = 1;
    /* Independently verified scratch/capsule, installed by this fixture. */
    if(Checksum((const volatile U8*)SCRATCH, LENGTH) != MAIL[10] ||
       Checksum((const volatile U8*)0x20000, CAPSULE_LENGTH) != CAPSULE_CRC) {
        return 1;
    }
    return ((U32(*)(void))0x20000)();
}

static U32 Geometry(void) {
    WORD(0xFFFFF110) &= 0x7FFF;
#ifdef NEO
    BYTE(0x4000AA) = 0x98;
    U32 result = 0xE009, total = 0;
    if(BYTE(0x400021) == 'Q' && BYTE(0x400023) == 'R' && BYTE(0x400025) == 'Y') {
        U32 exponent = BYTE(0x40004F), regions = BYTE(0x400059);
        MAIL[17] = regions;
        if(exponent >= 16 && exponent <= 22 && regions && regions <= 4) {
            U32 capacity = 1u << exponent;
            MAIL[18] = capacity;
            MAIL[19] = BYTE(0x400027) | ((U32)BYTE(0x400029) << 8);
            for(U32 r = 0; r < regions; ++r) {
                U32 a = 0x40005B + 8 * r;
                U32 count = 1u + BYTE(a) + ((U32)BYTE(a + 2) << 8);
                U32 size = ((U32)BYTE(a + 4) + ((U32)BYTE(a + 6) << 8)) << 8;
                if(!size) {
                    size = 128;
                }
                MAIL[20 + 2 * r] = count;
                MAIL[21 + 2 * r] = size;
                if(size & (size - 1)) {
                    total = 0;
                    break;
                }
                while(count--) {
                    if(size > capacity - total) {
                        total = 0;
                        goto GeometryDone;
                    }
                    total += size;
                }
            }
            if(total == capacity && MAIL[19] == 2) {
                result = 0;
            }
        }
    }
GeometryDone:
    BYTE(0x400AAA) = 0xF0;
    if(!result) {
        BYTE(0x400AAA) = 0xAA;
        BYTE(0x400555) = 0x55;
        BYTE(0x400AAA) = 0x90;
        U32 id = *(volatile U32*)0x400000;
        BYTE(0x400AAA) = 0xF0;
        MAIL[16] = id;
        if(id != 0x00202257u) {
            result = 0xE009;
        }
    }
    return result;
#else
    BYTE(0x400000) = 0x90;
    U32 id = *(volatile U32*)0x400000;
    BYTE(0x400000) = 0xFF;
    MAIL[16] = id;
    if(id != 0x89998999u) {
        return 0xE009;
    }
    /* Only the tested Micron byte-wide ID/map is admitted by this prototype. */
    MAIL[17] = 4;
    MAIL[18] = 0x100000;
    MAIL[19] = 1;
    MAIL[20] = 1;
    MAIL[21] = 0x4000;
    MAIL[22] = 2;
    MAIL[23] = 0x2000;
    MAIL[24] = 1;
    MAIL[25] = 0x18000;
    MAIL[26] = 7;
    MAIL[27] = 0x20000;
    return 0;
#endif
}

static U32 OwnedSector(void) {
    U32 cursor = 0x400000;
    for(U32 r = 0; r < MAIL[17]; ++r) {
        U32 count = MAIL[20 + 2 * r], size = MAIL[21 + 2 * r];
        while(count--) {
            if(TARGET >= cursor && TARGET < cursor + size) {
                return TARGET == cursor && LENGTH == size;
            }
            cursor += size;
        }
    }
    return 0;
}

__attribute__((section(".entry"))) U32 NativeDriver(void) {
    U16 sr, csa = WORD(0xFFFFF110);
    __asm__ volatile("move.w %%sr,%0\n\tori.w #0x700,%%sr" : "=d"(sr)::"cc", "memory");
    MAIL[3] = 1;
    MAIL[4] = 0xDEAD0000u;
    MAIL[6] = 0;
    U32 op = MAIL[1], result = 0, begin = 0, end = 0;
    if(op > 18) {
        result = 0xE00B;
    } else if(op == 0) {
        /* NULL begin is query-only. Never use nonnull begin for discovery. */
        result = Erase(TARGET, 0, &end);
        MAIL[7] = end;
        MAIL[16] = result;
        if(Geometry()) {
            result = 0xE009;
        }
    } else if(op == 12 || op == 14) {
        result = Geometry();
    } else if(op == 17) {
        result = Geometry();
        if(!result && !OwnedSector()) {
            result = 0xE005;
        }
    } else if(op == 2 || op == 3 || op == 4) {
        U32 address = MAIL[11], source = MAIL[12], length = MAIL[13];
        if(address < TARGET || address > TARGET + LENGTH || length > TARGET + LENGTH - address) {
            result = 0xE001;
        } else if(!length || source < SOURCE || source > SOURCE_END ||
                  length > SOURCE_END - source || ((source | address | length) & 1)) {
            result = 0xE002;
        } else {
            for(U32 i = 0; i < length; ++i) {
                if((BYTE(address + i) & BYTE(source + i)) != BYTE(source + i)) {
                    result = 0xE003;
                    break;
                }
            }
            if(!result) {
                result = Program(address, (const void*)source, length, 1);
            }
        }
    } else if(op == 5 || op == 6) {
        U16 value = 0x1234;
        result = Program(JOURNAL + 128, &value, 2, op != 5);
    } else {
        result = Geometry();
        if(!result && !OwnedSector()) {
            result = 0xE005;
        }
        if(!result) {
            for(U32 i = 0; i < LENGTH; ++i) {
                BYTE(SOURCE + i) = BYTE(SCRATCH + i);
            }
            U32 crc = Checksum((const volatile U8*)SOURCE, LENGTH);
            MAIL[10] = crc;
            Transaction t = {MAGIC,     MODEL,          TARGET,      LENGTH, SCRATCH, crc,
                             RAM_ENTRY, CAPSULE_LENGTH, CAPSULE_CRC, 0,      COMMIT,  0xFFFFFFFFu};
            t.headerCrc = Checksum((const volatile U8*)&t, 36);
            result = Program(JOURNAL, &t, sizeof t, 1);
            if(result ||
               Checksum((const volatile U8*)JOURNAL, 48) != Checksum((const volatile U8*)&t, 48)) {
                result = 0xE004;
            }
            if(!result) {
                MAIL[3] = 2;
                result = Erase(TARGET, &begin, &end);
                MAIL[8] = begin;
                MAIL[9] = end;
                if(!result && (begin != TARGET || end != TARGET + LENGTH)) {
                    result = 0xE005;
                }
                if(!result) {
                    for(U32 i = 0; i < LENGTH; ++i) {
                        if(BYTE(TARGET + i) != 0xFF) {
                            result = 0xE006;
                            break;
                        }
                    }
                }
                if(!result) {
                    MAIL[3] = 3;
                    result = Program(TARGET, (const void*)SOURCE, op == 18 ? 2 : LENGTH, 1);
                    if(!result && Checksum((const volatile U8*)TARGET, LENGTH) != crc) {
                        result = 0xE007;
                    }
                }
                if(result) {
                    /* Never return to FileManager while its sector is incomplete. */
                    U32 error = result;
                    if(Restore()) {
                        for(;;) {
                            __asm__ volatile("nop");
                        }
                    }
                    result = error;
                } else {
                    MAIL[3] = 4;
                    U32 done = 0;
                    result = Program(JOURNAL + 44, &done, 4, 1);
                }
            }
        }
    }
    WORD(0xFFFFF110) = csa;
    MAIL[5] = result;
    MAIL[3] = 5;
    __asm__ volatile("move.w %0,%%sr" ::"d"(sr) : "cc", "memory");
    return result;
}
