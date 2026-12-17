#include "os3k_rom_internal.h"

static uint16_t Word(uint32_t a) {
#ifdef OS3K_ROM_HOST
    extern uint8_t Memory[];
    return (uint16_t)Memory[a] << 8 | Memory[a + 1];
#else
    return *(const volatile uint16_t*)(uintptr_t)a;
#endif
}
static uint32_t Long(uint32_t a) {
    return (uint32_t)Word(a) << 16 | Word(a + 2);
}

static bool Code(uint32_t p, uint32_t begin, uint32_t end, unsigned bytes) {
    return !(p & 1) && p >= begin && p < end && bytes <= end - p;
}

/* Vector 10 dispatches A-line calls. Recognize both index masks, then
 * decode LEA table,A0. The mask is an addressing limit, not a promise
 * that all slots are populated. Check each requested slot separately. */
bool _OS3K_RomDispatch(uint32_t begin, uint32_t end, OS3K_RomTable* out) {
    if(!out) return false;
    *out = (OS3K_RomTable){0};
    if(begin < 0x400000 || end > 0x800000 || begin >= end) return false;
    uint32_t h = Long(10 * 4);
    if(!Code(h, begin, end, 26) || Long(h) != 0x206f0002 || Long(h + 4) != 0x30100280 ||
       (Long(h + 8) & ~0x400u) != 0x3fc || Word(h + 12) != 0x41f9 ||
       Long(h + 18) != 0xd1c05c8f || Long(h + 22) != 0x20504ed0)
        return false;
    uint32_t table = Long(h + 14);
    if(!Code(table, begin, end, 4)) return false;
    *out = (OS3K_RomTable){begin, end, table, Word(h + 10)};
    return true;
}

uint32_t _OS3K_RomTarget(const OS3K_RomTable* t, uint32_t index, uint32_t bytes) {
    if(!t || !bytes || index > t->mask / 4 ||
       !Code(t->table, t->begin, t->end, index * 4 + 4))
        return 0;
    uint32_t target = Long(t->table + index * 4);
    return Code(target, t->begin, t->end, bytes) ? target : 0;
}

bool _OS3K_FileGlobals(const OS3K_RomTable* table, uint32_t ramEnd, OS3K_FileGlobals* out) {
    if(!out) return false;
    *out = (OS3K_FileGlobals){0};
    if(ramEnd > 0x80000) return false;
    uint32_t find = _OS3K_RomTarget(table, 143, 10); /* AppletFindById */
    uint32_t tag = _OS3K_RomTarget(table, 126, 54);  /* FileFindByTag */
    uint32_t freeSpace = _OS3K_RomTarget(table, 107, 10); /* FileGetFreeSpace */
    if(!find || Long(find) != 0x2f077e00 ||
       Word(find + 4) != 0x227c ||
       !tag || Long(tag) != 0x48e70310 ||
       Word(tag + 4) != 0x2039 || Long(tag + 10) != 0xe7880680 ||
       Long(tag + 18) != 0x20402250 || Word(tag + 22) != 0x2039 ||
       Long(tag + 24) != Long(tag + 6) || Long(tag + 28) != 0xe7880680 ||
       Long(tag + 32) != Long(tag + 14) || Long(tag + 40) != 0x1e280004 ||
       Long(tag + 46) != 0xe788d087 || Long(tag + 50) != 0xe788d089 ||
       !freeSpace || Long(freeSpace) != 0x48e70f38 ||
       Word(freeSpace + 4) != 0x247c)
        return false;
    uint32_t directory = Long(find + 6), folders = Long(tag + 14);
    uint32_t clipboard = Long(freeSpace + 6);
    if((directory | folders | clipboard) & 1 || directory < 0x400 ||
       directory >= ramEnd || folders < directory + 128 || folders >= ramEnd ||
       clipboard != folders + 0x2508 || clipboard > ramEnd - 4)
        return false;
    *out = (OS3K_FileGlobals){directory, folders, clipboard};
    return true;
}
