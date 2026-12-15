#include "AppletWalk.h"
#include "UsbFiles.h"

/* Complete reviewed instruction shapes, not short magic-byte signatures.
 * Only listed operands vary. Their relationships are checked below. */
static const uint8_t OldAppend[] = {
    0x48, 0xE7, 0x00, 0x18, 0x28, 0x7C, 0x00, 0x40, 0x80, 0x00, 0x60, 0x2E, 0x42, 0xA7, 0x20,
    0x3C, 0x00, 0x00, 0x45, 0x58, 0x44, 0x80, 0x06, 0x80, 0x00, 0x03, 0xB8, 0x00, 0x2F, 0x00,
    0x2F, 0x0C, 0x61, 0x00, 0x02, 0x38, 0x4F, 0xEF, 0x00, 0x0C, 0x4A, 0x00, 0x67, 0x0A, 0x26,
    0x4C, 0xD7, 0xEC, 0x00, 0x04, 0x28, 0x4B, 0x60, 0x04, 0x20, 0x0C, 0x60, 0x0A, 0xB9, 0xFC,
    0x00, 0x4B, 0xFF, 0x78, 0x65, 0xCA, 0x70, 0x00, 0x4C, 0xDF, 0x18, 0x00, 0x4E, 0x75,
};
static const uint8_t NewAppend[] = {
    0x48, 0xE7, 0x00, 0x18, 0x28, 0x79, 0x00, 0x00, 0x0E, 0x8A, 0x60, 0x2E, 0x42, 0xA7,
    0x20, 0x3C, 0x00, 0x01, 0x50, 0x9C, 0x44, 0x80, 0x06, 0x80, 0x00, 0x07, 0xB8, 0x00,
    0x2F, 0x00, 0x2F, 0x0C, 0x61, 0x00, 0x02, 0x70, 0x4F, 0xEF, 0x00, 0x0C, 0x4A, 0x00,
    0x67, 0x0A, 0x26, 0x4C, 0xD7, 0xEC, 0x00, 0x04, 0x28, 0x4B, 0x60, 0x04, 0x20, 0x0C,
    0x60, 0x12, 0x20, 0x3C, 0xFF, 0xFF, 0xFF, 0x78, 0xD0, 0xB9, 0x00, 0x00, 0x0E, 0x8E,
    0xB9, 0xC0, 0x65, 0xC2, 0x70, 0x00, 0x4C, 0xDF, 0x18, 0x00, 0x4E, 0x75,
};
static const uint8_t OldValidator[] = {
    0x2F, 0x0A, 0x22, 0x6F, 0x00, 0x08, 0x0C, 0x91, 0xC0, 0xFF, 0xEE, 0xAD, 0x66, 0x72, 0x0C, 0xA9,
    0x00, 0x0B, 0x80, 0x00, 0x00, 0x04, 0x62, 0x68, 0x4A, 0x2F, 0x00, 0x13, 0x67, 0x12, 0x20, 0x3C,
    0xFF, 0x00, 0x00, 0x00, 0xC0, 0xA9, 0x00, 0x10, 0x0C, 0x80, 0xFF, 0x00, 0x00, 0x00, 0x66, 0x50,
    0x20, 0x49, 0xD1, 0xE9, 0x00, 0x04, 0xB1, 0xFC, 0x00, 0x4C, 0x00, 0x00, 0x62, 0x42, 0x24, 0x48,
    0x0C, 0xA2, 0xCA, 0xFE, 0xFE, 0xED, 0x67, 0x0A, 0x5D, 0x88, 0x0C, 0x90, 0xCA, 0xFE, 0xFE, 0xED,
    0x66, 0x2E, 0x20, 0x3C, 0x00, 0x00, 0x45, 0x58, 0x44, 0x80, 0x06, 0x80, 0x00, 0x03, 0xD8, 0x00,
    0x22, 0x29, 0x00, 0x08, 0xB2, 0x80, 0x62, 0x18, 0x20, 0x2F, 0x00, 0x0C, 0xB0, 0x81, 0x65, 0x10,
    0x4A, 0xA9, 0x00, 0x84, 0x67, 0x0A, 0x0C, 0xA9, 0x00, 0x0B, 0x80, 0x00, 0x00, 0x84, 0x63, 0x04,
    0x42, 0x00, 0x60, 0x02, 0x70, 0x01, 0x24, 0x5F, 0x4E, 0x75,
};
static const uint8_t NewValidator[] = {
    0x48, 0xE7, 0x00, 0x22, 0x22, 0x6F, 0x00, 0x0C, 0x0C, 0x91, 0xC0, 0xFF, 0xEE, 0xAD, 0x66, 0x00,
    0x00, 0x82, 0x2C, 0x7C, 0x00, 0x00, 0x0E, 0x8E, 0x20, 0x16, 0x90, 0xB9, 0x00, 0x00, 0x0E, 0x8A,
    0x22, 0x29, 0x00, 0x04, 0xB2, 0x80, 0x62, 0x6A, 0x4A, 0x2F, 0x00, 0x17, 0x67, 0x12, 0x20, 0x3C,
    0xFF, 0x00, 0x00, 0x00, 0xC0, 0xA9, 0x00, 0x10, 0x0C, 0x80, 0xFF, 0x00, 0x00, 0x00, 0x66, 0x52,
    0x20, 0x49, 0xD1, 0xE9, 0x00, 0x04, 0xB1, 0xD6, 0x62, 0x48, 0x24, 0x48, 0x0C, 0xA2, 0xCA, 0xFE,
    0xFE, 0xED, 0x67, 0x0A, 0x5D, 0x88, 0x0C, 0x90, 0xCA, 0xFE, 0xFE, 0xED, 0x66, 0x34, 0x20, 0x3C,
    0x00, 0x01, 0x50, 0x9C, 0x44, 0x80, 0x06, 0x80, 0x00, 0x07, 0xD8, 0x00, 0x22, 0x29, 0x00, 0x08,
    0xB2, 0x80, 0x62, 0x1E, 0x20, 0x2F, 0x00, 0x10, 0xB0, 0x81, 0x65, 0x16, 0x4A, 0xA9, 0x00, 0x84,
    0x67, 0x10, 0x20, 0x16, 0x90, 0xB9, 0x00, 0x00, 0x0E, 0x8A, 0x22, 0x29, 0x00, 0x84, 0xB2, 0x80,
    0x63, 0x04, 0x42, 0x00, 0x60, 0x02, 0x70, 0x01, 0x4C, 0xDF, 0x44, 0x00, 0x4E, 0x75,
};

static uint16_t Read16(uint32_t address) {
    return (uint16_t)UsbFilesMemoryByte(address) << 8 | UsbFilesMemoryByte(address + 1);
}

static uint32_t Read32(uint32_t address) {
    return (uint32_t)Read16(address) << 16 | Read16(address + 2);
}

static bool MatchesInstructions(uint32_t address, const uint8_t* bytes, unsigned size,
                                const uint8_t* operands) {
    for(unsigned i = 0; i < size; ++i) {
        bool operand = false;
        for(unsigned j = 0; operands[j] != 255; j += 2) {
            if(i >= operands[j] && i < operands[j] + operands[j + 1]) {
                operand = true;
            }
        }
        if(!operand && UsbFilesMemoryByte(address + i) != bytes[i]) {
            return false;
        }
    }
    return true;
}

static bool IsRamWord(uint32_t address) {
    return !(address & 1) && address >= 0x400 && address <= 0x7FFF8;
}

static bool ReadScannerCandidate(uint32_t address, uint32_t codeBegin, uint32_t codeEnd,
                                 AppletLayout* out) {
    static const uint8_t oldAppendOperands[] = {6, 4, 16, 4, 24, 4, 34, 2, 60, 4, 255};
    static const uint8_t newAppendOperands[] = {6, 4, 16, 4, 24, 4, 34, 2, 66, 4, 255};
    static const uint8_t oldValidatorOperands[] = {16, 4, 56, 4, 84, 4, 92, 4, 120, 4, 255};
    static const uint8_t newValidatorOperands[] = {20, 4, 28, 4, 96, 4, 104, 4, 134, 4, 255};
    bool newer = Read16(address + 4) == 0x2879;
    unsigned size = newer ? sizeof NewAppend : sizeof OldAppend;
    if(codeEnd - address < size ||
       !MatchesInstructions(address, newer ? NewAppend : OldAppend, size,
                            newer ? newAppendOperands : oldAppendOperands)) {
        return false;
    }
    int32_t displacement = (int16_t)Read16(address + 34);
    uint32_t validator = address + 34 + displacement;
    unsigned validationSize = newer ? sizeof NewValidator : sizeof OldValidator;
    if((validator & 1) || validator < codeBegin || validator > codeEnd ||
       codeEnd - validator < validationSize ||
       !MatchesInstructions(validator, newer ? NewValidator : OldValidator, validationSize,
                            newer ? newValidatorOperands : oldValidatorOperands)) {
        return false;
    }
    uint32_t begin, end;
    if(newer) {
        uint32_t beginWord = Read32(address + 6), endWord = Read32(address + 66);
        if(!IsRamWord(beginWord) || !IsRamWord(endWord) || beginWord == endWord ||
           Read32(validator + 20) != endWord || Read32(validator + 28) != beginWord ||
           Read32(validator + 134) != beginWord) {
            return false;
        }
        begin = Read32(beginWord);
        end = Read32(endWord);
    } else {
        begin = Read32(address + 6);
        uint32_t stop = Read32(address + 60);
        if(stop > 0x800000 - 0x88) {
            return false;
        }
        end = stop + 0x88;
        if(Read32(validator + 56) != end || Read32(validator + 16) != end - begin ||
           Read32(validator + 120) != end - begin) {
            return false;
        }
    }
    uint32_t ramBase = Read32(address + 16), ceiling = Read32(address + 24);
    uint32_t ramTop = Read32(validator + (newer ? 104 : 92));
    if(Read32(validator + (newer ? 96 : 84)) != ramBase || (begin & 1) || (end & 1) ||
       begin < 0x408000 || begin >= end || end > 0x800000 || end - begin <= 0x88 || (ramBase & 1) ||
       (ramTop & 1) || ramBase < 0x400 || ramBase >= ceiling || ceiling > ramTop ||
       ramTop > 0x80000) {
        return false;
    }
    *out = (AppletLayout){begin, end, ramBase, ramTop, ceiling - ramBase, address, validator};
    return true;
}

bool AppletWalkDiscover(uint32_t codeBegin, uint32_t codeEnd, uint32_t systemHeader,
                        AppletLayout* layout) {
    *layout = (AppletLayout){0};
    if((codeBegin & 1) || (codeEnd & 1) || codeBegin < 0x400000 || codeEnd > 0x800000 ||
       codeBegin >= codeEnd || codeEnd - codeBegin < 136 || (systemHeader & 1) ||
       systemHeader < codeBegin || systemHeader > codeEnd - 136 ||
       Read32(systemHeader) != 0xC0FFEEADu || Read16(systemHeader + 20) != 0) {
        return false;
    }
    bool found = false;
    for(uint32_t address = codeBegin; address <= codeEnd - 74; address += 2) {
        if(Read32(address) != 0x48E70018u) {
            continue;
        }
        AppletLayout candidate;
        if(!ReadScannerCandidate(address, codeBegin, codeEnd, &candidate)) {
            continue;
        }
        if(candidate.begin <= systemHeader && systemHeader < candidate.end) {
            continue;
        }
        if(found) {
            *layout = (AppletLayout){0};
            return false;
        }
        *layout = candidate;
        found = true;
    }
    return found;
}

void AppletWalkBegin(const AppletLayout* layout, AppletWalkMode mode, AppletWalkState* state) {
    *state = (AppletWalkState){0};
    state->cursor = layout->begin;
    state->ramRemaining = layout->ramBudget;
    state->mode = mode;
    if((layout->begin & 1) || (layout->end & 1) || layout->begin < 0x408000 ||
       layout->end > 0x800000 || layout->begin >= layout->end ||
       layout->end - layout->begin <= 0x88 || layout->ramBase >= layout->ramTop ||
       layout->ramBudget > layout->ramTop - layout->ramBase) {
        state->stop = APPLET_WALK_UNSAFE;
    }
}
#ifdef APPLET_WALK_HOST
extern bool AppletWalkValidate(uint32_t routine, uint32_t address, uint32_t ram);
#else
static bool AppletWalkValidate(uint32_t routine, uint32_t address, uint32_t ram) {
    return ((bool (*)(uint32_t, uint32_t, uint32_t))routine)(address, ram, 0);
}
#endif
bool AppletWalkNext(const AppletLayout* layout, AppletWalkState* state, AppletWalkEntry* entry) {
    if(state->stop != APPLET_WALK_MORE) {
        return false;
    }
    uint32_t address = state->cursor;
    /* This window is used by the append scanner, not the startup loop. */
    if(state->mode == APPLET_WALK_TAIL && address >= layout->end - 0x88) {
        state->stop = APPLET_WALK_FULL;
        return false;
    }
    if(address > layout->end || layout->end - address < 4) {
        state->stop = APPLET_WALK_FULL;
        return false;
    }
    state->stop = APPLET_WALK_INVALID;
    if(Read32(address) != 0xC0FFEEADu) {
        return false;
    }
    if(layout->end - address < 136) {
        state->stop = APPLET_WALK_UNSAFE;
        return false;
    }
    uint32_t size = Read32(address + 4);
    /* The native code lacks these guards: never reproduce a zero-step loop,
     * odd-address fault, wrapped end, or footer read before the image. */
    if(size < 6 || (size & 1) || size > layout->end - address) {
        state->stop = APPLET_WALK_UNSAFE;
        return false;
    }
    uint32_t end = address + size;
    if(!AppletWalkValidate(layout->validatorRoutine, address, state->ramRemaining)) {
        return false;
    }
    uint32_t ram = Read32(address + 8), flags = Read32(address + 16);
    bool live = (flags & 0xFF000000u) == 0xFF000000u;
    *entry = (AppletWalkEntry){address, size, ram, flags, Read16(address + 20), live};
    state->cursor = end;
    if(live) {
        state->liveBytes += size;
        if(state->mode == APPLET_WALK_STARTUP) {
            state->ramRemaining -= ram;
        }
    } else {
        state->deletedBytes += size;
    }
    ++state->count;
    state->stop = APPLET_WALK_MORE;
    return true;
}

bool AppletWalkTail(const AppletLayout* layout, uint32_t* append) {
    AppletWalkState state;
    AppletWalkEntry entry;
    *append = 0;
    AppletWalkBegin(layout, APPLET_WALK_TAIL, &state);
    while(AppletWalkNext(layout, &state, &entry)) {
    }
    if(state.stop == APPLET_WALK_UNSAFE) {
        return false;
    }
    if(state.stop != APPLET_WALK_FULL) {
        *append = state.cursor;
    }
    return true;
}
