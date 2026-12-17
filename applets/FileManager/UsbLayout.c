#include "Platform.h"
#include "UsbLayout.h"
#include "os3k_rom_internal.h"
#include "UsbFiles.h"

/* Every instruction and operand below is word aligned. */
static uint16_t Word(uint32_t a) {
#ifdef __m68k__
    return *(const volatile uint16_t*)a;
#else
    return (uint16_t)UsbFilesMemoryByte(a) << 8 | UsbFilesMemoryByte(a + 1);
#endif
}
static uint32_t Long(uint32_t a) {
    return (uint32_t)Word(a) << 16 | Word(a + 2);
}

static bool Code(uint32_t p, uint32_t begin, uint32_t end, unsigned bytes) {
    return !(p & 1) && p >= begin && p < end && bytes <= end - p;
}

/* Verify the callback's two native backend calls and derive the board byte. */
static uint32_t BoardDispatch(uint32_t p, uint32_t begin, uint32_t end, uint32_t directory) {
    if(!Code(p, begin, end, 26) || Long(p) != 0x0c390002 ||
       Long(p + 8) != 0x66084eb9 || Long(p + 16) != 0x60064eb9 || Word(p + 24) != 0x4e75 ||
       !Code(Long(p + 12), begin, end, 2) || !Code(Long(p + 20), begin, end, 2))
        return 0;
    uint32_t board = Long(p + 4);
    return board >= 0x400 && board < directory ? board : 0;
}

/* Independently derive the slot from the IRQ registration routine. Its
 * mask mapper branches on 1<<20 to MOVEQ #index,D0 / MOVE.L D0,(A4). */
static uint32_t RegisteredSlot(uint32_t p, uint32_t begin, uint32_t end) {
    if(!Code(p, begin, end, 72) || Long(p) != 0x48e70300 || Word(p + 14) != 0x6100 ||
       Long(p + 34) != 0xe5880680 || Long(p + 58) != 0xe5880680 ||
       Long(p + 38) != Long(p + 62) || Long(p + 66) != 0x204020af || Word(p + 70) != 20)
        return 0;
    uint32_t mapper = p + 16 + (int16_t)Word(p + 16);
    if(!Code(mapper, begin, p, 8) || Long(mapper) != 0x48e70108) return 0;
    for(uint32_t a = mapper; a + 8 <= p; a += 2) {
        if(Long(a) != 0x0c800010 || Word(a + 4) || (Word(a + 6) >> 8) != 0x67) continue;
        uint32_t target = a + 8 + (int8_t)Word(a + 6);
        if(!Code(target, mapper, p, 4) || (Word(target) & 0xfff0) != 0x7000 ||
           Word(target + 2) != 0x2880 || Long(p + 38) >= 0x80000)
            return 0;
        return Long(p + 38) + 4 * (Word(target) & 15);
    }
    return 0;
}

bool UsbLayoutDiscover(uint32_t hardware, uint32_t directory, UsbLayout* out) {
    if(!out) return false;
    *out = (UsbLayout){0};
    bool neo = FM_HARDWARE ? FM_HARDWARE == 2 : hardware == 2;
    if(!FM_SUPPORTS(hardware) || directory < 0x400 || (directory & 1) ||
       directory > (neo ? 0x80000 : 0x40000) - 128)
        return false;

    /* Find the package containing System within the smallest mapped device.
     * No reads in a hypothetical upper 2 MiB on Neo. */
    uint32_t limit = neo ? 0x600000 : 0x500000;
    uint32_t system = Long(directory), begin = 0, end = 0;
    if((system & 1) || system < 0x400000 || system > limit - 136)
        return false;
    for(uint32_t a = 0x400000; a <= system; a += 0x10000) {
        uint32_t n = Long(a + 0x54);
        if(Long(a) != 0xffffffff || Word(a + 4) != 1 || Long(a + 0x50) != a ||
           Long(a + 0x48) != system - a || n > limit - a || n < system - a + 136)
            continue;
        if(begin) return false;
        begin = a;
        end = a + n;
    }
    AppletLayout layout;
    if(!begin || !AppletWalkDiscover(begin, end, system, &layout) ||
       layout.ramTop != (neo ? 0x7d800 : 0x3d800) ||
       layout.ramBase != Long(system + 8) + 4 ||
       (layout.begin < end && layout.end > begin) || (!neo && layout.end > limit))
        return false;

    OS3K_RomTable table;
    OS3K_FileGlobals files;
    if(!_OS3K_RomDispatch(begin, end, &table) ||
       !_OS3K_FileGlobals(&table, layout.ramBase, &files) || files.directory != directory)
        return false;
    uint32_t folders = files.folders;
    uint32_t first = 0, heap = 0, callback = 0, board = 0, slot = 0, registered = 0;
    unsigned wrappers = 0, registrations = 0;
    for(uint32_t a = begin; a + 32 <= end; a += 2) {
        switch(Word(a)) {
        case 0x7c00: /* native file initialization, 72-byte stride */
            if(a + 220 <= end && Word(a + 2) == 0x287c &&
               Long(a + 8) == 0x2006e788 && Long(a + 12) == 0xd086e788) {
                if(first) return false;
                first = Long(a + 4);
                uint32_t p = a + 202;
                if(Word(p) != 0x23cc) p += 2;
                if(Word(p) != 0x23cc || Long(p + 2) != first + 0x2404 ||
                   Word(p + 6) != 0x23cc || Long(p + 8) != files.clipboardSlot ||
                   Word(p + 12) != 0x42b9 || Long(p + 14) != first + 0x2400)
                    return false;
            }
            break;
        case 0x2028: /* advance heap, then clear per-applet accounting */
            if(Long(a + 2) == 0x0008d1b9 && Long(a + 10) == 0x42b46800 &&
               Word(a + 14) == 0x207c && Long(a + 16) + 128 == Long(a + 6)) {
                if(heap) return false;
                heap = Long(a + 6);
            }
            break;
        case 0x48e7:
            if(Long(a + 2) == 0xc1c02e38 && Long(a + 6) == 0xf30c0807 &&
               Word(a + 10) == 20 && Word(a + 14) == 0x4ab9 &&
               (Word(a + 12) >> 8) == 0x67 &&
               Long(a + 20) == 0x670a2079 && Long(a + 24) == Long(a + 16) &&
               Word(a + 28) == 0x4e90) {
                slot = Long(a + 16);
                ++wrappers;
            }
            break;
        case 0x4879:
            if(Long(a + 6) == 0x48790010 && Long(a + 10) == 0x00004eb9 &&
               Code(Long(a + 2), begin, end, 2)) {
                registered = RegisteredSlot(Long(a + 14), begin, end);
                if(neo) {
                    callback = Long(a + 2);
                    board = BoardDispatch(callback, begin, end, directory);
                }
                ++registrations;
            }
            break;
        }
    }
    /* 32 folder entries, 128 records of 72 bytes, then native globals. */
    if(first != folders + 256 || heap != first + 0x250c || heap + 4 > layout.ramBase)
        return false;
    bool controller = wrappers == 1 && registrations == 1 && registered == slot &&
                      !(slot & 1) && slot >= heap + 4 && slot <= layout.ramBase - 4 &&
                      (!neo || board);
    *out = (UsbLayout){layout, directory, folders, begin, end, callback, slot, board,
                       files.clipboardSlot, controller};
    return true;
}
