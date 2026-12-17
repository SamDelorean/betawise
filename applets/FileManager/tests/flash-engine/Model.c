#define _GNU_SOURCE
#include "FlashEngine.h"
#include "Platform.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
uint16_t FlashTestSR;
static unsigned mode, stage, busy, reads, pulses, error, stuck, corrupt;
static unsigned actualFamily;
static uint32_t target;
static uint16_t expected;
#define BYTE(address) (*(uint8_t*)(uintptr_t)(address))
#define WORD(address) (*(uint16_t*)(uintptr_t)(address))
extern int32_t FlashWorker(FlashCommand*);

static uint16_t ArrayRead(const FlashCommand* request, uint32_t address) {
    return request->width == 1 ? BYTE(address) : ((uint16_t)BYTE(address) << 8) | BYTE(address + 1);
}

uint16_t FlashTestRead(const FlashCommand* request, uint32_t address) {
    assert((FlashTestSR & 0x700) == 0x700 && (request->width == 1 || !(address & 1)));
    if(mode == 1) {
        return address == request->base ? (actualFamily == 1 ? 0x89 : 0x20) : 0x99;
    }
    if(mode == 3) {
        unsigned index = (address - request->base) >> request->reserved;
        unsigned value = index == 0x10 ? 'Q' : index == 0x11 ? 'R' : index == 0x12 ? 'Y' : 0;
        return request->commandMask == 0xffff ? value * 257 : value;
    }
    if(mode == 2) {
        ++reads;
        if(stuck && reads > 10000) {
            _Exit(73); /* Observer ends a still-busy worker. */
        }
        unsigned waiting = stuck || busy;
        if(busy) {
            --busy;
        }
        if(actualFamily == 1) {
            return waiting ? 0 : (request->commandMask & 0x8080) | (error ? 0x10 : 0);
        }
        if(waiting || error) {
            return ((expected ^ (request->commandMask & 0x8080)) & ~0x2020) | (error ? 0x20 : 0);
        }
        return ArrayRead(request, address);
    }
    return ArrayRead(request, address);
}

static void StartOperation(const FlashCommand* request, uint32_t address, uint16_t value) {
    target = address;
    expected = value;
    mode = 2;
    busy = 3;
    reads = 0;
    ++pulses;
    if(!error) {
        if(request->width == 1) {
            BYTE(address) &= value;
        } else {
            BYTE(address) &= value >> 8;
            BYTE(address + 1) &= value;
        }
        if(corrupt) {
            BYTE(address) ^= 1;
        }
    }
}

void FlashTestWrite(const FlashCommand* request, uint32_t address, uint16_t value) {
    assert((FlashTestSR & 0x700) == 0x700 && (request->width == 1 || !(address & 1)));
    if(stage == 9) {
        stage = 0;
        StartOperation(request, address, value);
        return;
    }
    uint16_t command = value & 255;
    if(value == (request->width == 1 ? 0xff : 0xffff) ||
       value == (request->width == 1 ? 0xf0 : 0xf0f0)) {
        mode = stage = 0;
        return;
    }
    if(request->width == 2) {
        assert(value == (request->commandMask == 0xffff ? command * 257 : command));
    }
    if((actualFamily == 1 && command == 0xff) || (actualFamily == 2 && command == 0xf0)) {
        mode = stage = 0;
        return;
    }
    if(command == 0x98 && address == request->base + (0x55u << request->reserved)) {
        mode = 3;
        stage = 0;
        return;
    }
    if(actualFamily == 1) {
        if(command == 0x90) {
            mode = 1;
        } else if(command == 0x40) {
            stage = 9;
        } else if(command == 0xd0) {
            memset((void*)(uintptr_t)address, 255, 256);
            StartOperation(request, address, request->width == 1 ? 255 : 65535);
        } else if(command == 0x20) {
            assert(address == 0x401000);
        } else if(request->family == actualFamily) {
            assert(command == 0x50 || command == 0x70);
        }
        return;
    }
    if(!stage) {
        if(request->family != actualFamily && command == 0x90) {
            return;
        }
        assert(address == request->base + request->unlock1 && command == 0xaa);
        stage = 1;
    } else if(stage == 1) {
        assert(address == request->base + request->unlock2 && command == 0x55);
        stage = 2;
    } else if(stage == 2) {
        assert(address == request->base + request->unlock1);
        if(command == 0x90) {
            mode = 1;
            stage = 0;
        } else if(command == 0xa0) {
            stage = 9;
        } else {
            assert(command == 0x80);
            stage = 3;
        }
    } else if(stage == 3) {
        assert(address == request->base + request->unlock1 && command == 0xaa);
        stage = 4;
    } else if(stage == 4) {
        assert(address == request->base + request->unlock2 && command == 0x55);
        stage = 5;
    } else {
        assert(stage == 5 && command == 0x30);
        stage = 0;
        memset((void*)(uintptr_t)address, 255, 256);
        StartOperation(request, address, request->width == 1 ? 255 : 65535);
    }
}

static void MapTestMemory(uintptr_t address, unsigned size) {
    assert(mmap((void*)address, size, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == (void*)address);
}

int main(int argc, char** argv) {
    (void)argv;
    MapTestMemory(0x400000, 0x10000);
    MapTestMemory(0x100000, 0x10000);
    MapTestMemory(0xfffff000, 0x1000);
    unsigned tests = 0;
    for(unsigned family = 1; family <= 2; ++family) {
        for(unsigned variant = 0; variant < 3; ++variant) {
            FlashCommand request = {0};
            request.base = 0x400000;
            request.family = family;
            actualFamily = family;
            request.width = variant ? 2 : 1;
            request.commandMask = variant == 2 ? 0xffff : 0xff;
            request.unlock1 = request.width == 2 ? 0xaaa : 0x555;
            request.unlock2 = request.width == 2 ? 0x554 : 0x2aa;
            memset((void*)0x400000, 255, 0x10000);
            mode = stage = busy = reads = pulses = error = 0;
            FlashTestSR = 0x2300;
            WORD(0xfffff110) = 0x8007;
            if(FM_BUS_WIDTH && request.width != FM_BUS_WIDTH) {
                assert(FlashWorker(&request) == FLASH_ENGINE_DEVICE);
                assert(!reads && !pulses && FlashTestSR == 0x2300 && WORD(0xfffff110) == 0x8007);
                continue;
            }
            request.operation = 0;
            assert(!FlashWorker(&request) && request.manufacturer == (family == 1 ? 0x89 : 0x20));
            request.family = family ^ 3;
            assert(!FlashWorker(&request) && mode == 0 && pulses == 0);
            request.family = family;
            request.operation = FLASH_ENGINE_QUERY;
            request.reserved = request.width == 2 ? 1 : 0;
            request.source = 0x100000;
            request.length = 128;
            assert(!FlashWorker(&request) && mode == 0 && request.status == request.commandMask);
            assert(BYTE(request.source + 0x21) == 'Q' && BYTE(request.source + 0x23) == 'R' &&
                   BYTE(request.source + 0x25) == 'Y');
            request.reserved = 0;
            for(unsigned i = 0; i < 260; ++i) {
                BYTE(0x100000 + i) = (i * 13) & 127;
            }
            request.operation = 1;
            request.address = 0x401001;
            request.source = 0x100001;
            request.length = 257;
            request.polls = 1000;
            assert(!FlashWorker(&request) && request.completed == 257);
            assert(BYTE(0x401000) == 255 && BYTE(0x401102) == 255);
            for(unsigned i = 1; i < 258; ++i) {
                assert(BYTE(0x401000 + i) == BYTE(0x100000 + i));
            }
            unsigned before = pulses;
            assert(!FlashWorker(&request) && pulses == before);
            request.address = 0x402000;
            request.source = 0x100000;
            request.length = 1;
            request.polls = 0;
            assert(FlashWorker(&request) == FLASH_ENGINE_LATE && request.late);
            request.address = 0x403000;
            request.polls = 1000;
            error = 1;
            assert(FlashWorker(&request) == FLASH_ENGINE_DEVICE);
            error = 0;
            request.address = 0x403100;
            corrupt = 1;
            assert(FlashWorker(&request) == FLASH_ENGINE_VERIFY && request.completed == 0);
            corrupt = 0;
            request.operation = 2;
            request.address = 0x401000;
            request.length = 256;
            assert(!FlashWorker(&request) && request.completed == 256);
            assert(!mode && !stage && FlashTestSR == 0x2300 && WORD(0xfffff110) == 0x8007);
            ++tests;
            if(argc > 1) {
                request.operation = 1;
                request.address = 0x404000;
                request.length = 1;
                request.polls = 0;
                stuck = 1;
                (void)FlashWorker(&request);
                return 1;
            }
        }
    }
    printf("PASS %u CUI profiles: IDs, odd writes, lanes, unchanged, late/error/verify, erase, "
           "restore\n",
           tests);
    return 0;
}
