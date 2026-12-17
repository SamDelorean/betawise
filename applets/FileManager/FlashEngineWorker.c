/* Standalone, copied as one audited PIC blob. No SDK, globals, literal tables,
 * library helpers or calls outside this blob. All MMIO values are passed in. */
#include "Platform.h"
#include "FlashEngine.h"
#define BYTE(a) (*(volatile uint8_t*)(uintptr_t)(a))
#define WORD(a) (*(volatile uint16_t*)(uintptr_t)(a))
#define INLINE static __attribute__((always_inline)) inline

/* The AS3000 uses an 8-bit bus and Neo a 16-bit bus. Check the command
 * before changing chip selects, then fold the unused bus operations away. */
INLINE unsigned BusWidth(const FlashCommand* command) {
    return FM_BUS_WIDTH ? FM_BUS_WIDTH : command->width;
}

INLINE uint16_t ReadBus(const FlashCommand* command, uint32_t address) {
#ifdef FLASH_ENGINE_TEST
    extern uint16_t FlashTestRead(const FlashCommand*, uint32_t);
    return FlashTestRead(command, address);
#else
    return BusWidth(command) == 1 ? BYTE(address) : WORD(address);
#endif
}

INLINE void WriteBus(const FlashCommand* command, uint32_t address, uint16_t value) {
#ifdef FLASH_ENGINE_TEST
    extern void FlashTestWrite(const FlashCommand*, uint32_t, uint16_t);
    FlashTestWrite(command, address, value);
#else
    if(BusWidth(command) == 1) {
        BYTE(address) = value;
    } else {
        WORD(address) = value;
    }
#endif
}

static __attribute__((noinline)) void SendCommand(const FlashCommand* command, uint32_t address,
                                                  uint8_t value) {
    uint16_t word = value;
    if(BusWidth(command) == 2 && command->commandMask == 0xffff) {
        word |= (uint16_t)value << 8;
    }
    WriteBus(command, address, word);
}

static __attribute__((noinline)) void RestoreReadArray(const FlashCommand* command) {
    SendCommand(command, command->base, command->family == FLASH_ENGINE_INTEL ? 0xff : 0xf0);
}
#ifndef FLASH_RECOVERY_ONLY
static __attribute__((noinline)) void ResetBoth(const FlashCommand* command) {
    WriteBus(command, command->base, BusWidth(command) == 1 ? 0xf0 : 0xf0f0);
    WriteBus(command, command->base, BusWidth(command) == 1 ? 0xff : 0xffff);
}
#endif
static __attribute__((noinline)) void UnlockAmd(const FlashCommand* command) {
    SendCommand(command, command->base + command->unlock1, 0xaa);
    SendCommand(command, command->base + command->unlock2, 0x55);
}

static __attribute__((noinline)) int32_t WaitForReady(FlashCommand* command, uint32_t address,
                                                      uint16_t expected) {
    uint32_t remaining = command->polls;
    uint16_t ready = command->commandMask & 0x8080;
    for(;;) {
        uint16_t status =
            ReadBus(command, command->family == FLASH_ENGINE_INTEL ? command->base : address);
        command->status = status;
        if(command->family == FLASH_ENGINE_INTEL) {
            if((status & ready) == ready) {
                return status & (command->commandMask & 0x7e7e) ? FLASH_ENGINE_DEVICE : 0;
            }
        } else {
            uint16_t busy = (status ^ expected) & ready;
            if(!busy) {
                return 0;
            }
            if(status & (busy >> 2)) {
                status = ReadBus(command, address);
                command->status = status;
                if((status ^ expected) & ready) {
                    return FLASH_ENGINE_DEVICE;
                }
                return 0;
            }
        }
        if(remaining) {
            --remaining;
        } else {
            command->late = 1; /* Never fetch ROM while the device remains busy. */
        }
    }
}

__attribute__((section(".entry"))) int32_t FlashWorker(FlashCommand* command) {
    if(FM_HARDWARE && command->width != FM_BUS_WIDTH) {
        return FLASH_ENGINE_DEVICE;
    }
    uint16_t savedStatus, chipSelect = WORD(0xfffff110u);
#ifdef FLASH_ENGINE_TEST
    extern uint16_t FlashTestSR;
    savedStatus = FlashTestSR;
    FlashTestSR |= 0x700;
#else
    __asm__ volatile("move.w %%sr,%0\n\tori.w #0x700,%%sr" : "=d"(savedStatus)::"cc", "memory");
#endif
    WORD(0xfffff110u) = chipSelect & 0x7fff;
    command->completed = 0;
    command->status = 0;
    command->late = 0;
    int32_t result = 0;
#ifndef FLASH_RECOVERY_ONLY
    if(command->operation == FLASH_ENGINE_IDENTIFY) {
        ResetBoth(command);
        if(command->family == FLASH_ENGINE_AMD) {
            UnlockAmd(command);
            SendCommand(command, command->base + command->unlock1, 0x90);
        } else {
            SendCommand(command, command->base, 0x90);
        }
        command->manufacturer = ReadBus(command, command->base);
        command->device = ReadBus(command, command->base + (BusWidth(command) << command->reserved));
    } else if(command->operation == FLASH_ENGINE_QUERY) {
        ResetBoth(command);
        uint32_t a = command->base + (0x10u << command->reserved);
        int original = (ReadBus(command, a) & 255) == 'Q' &&
                       (ReadBus(command, a + (1u << command->reserved)) & 255) == 'R' &&
                       (ReadBus(command, a + (2u << command->reserved)) & 255) == 'Y';
        SendCommand(command, command->base + (0x55u << command->reserved), 0x98);
        for(uint32_t i = 0; i < command->length; ++i) {
            uint16_t value = ReadBus(command, command->base + (i << command->reserved));
            BYTE(command->source + i * 2) = value >> 8;
            BYTE(command->source + i * 2 + 1) = value;
        }
        uint8_t q = BYTE(command->source + 0x21), r = BYTE(command->source + 0x23),
                y = BYTE(command->source + 0x25);
        uint8_t hq = BYTE(command->source + 0x20), hr = BYTE(command->source + 0x22),
                hy = BYTE(command->source + 0x24);
        if(original || q != 'Q' || r != 'R' || y != 'Y') {
            result = FLASH_ENGINE_DEVICE;
        } else if(BusWidth(command) == 1 || (!hq && !hr && !hy)) {
            command->status = 0xff;
        } else if(hq == 'Q' && hr == 'R' && hy == 'Y') {
            command->status = 0xffff;
        } else {
            result = FLASH_ENGINE_DEVICE;
        }
        command->completed = command->length;
    } else
#endif
        if(command->operation == FLASH_ENGINE_ERASE) {
        if(command->family == FLASH_ENGINE_INTEL) {
            SendCommand(command, command->base, 0x50);
            SendCommand(command, command->address, 0x20);
            SendCommand(command, command->address, 0xd0);
            SendCommand(command, command->base, 0x70);
        } else {
            UnlockAmd(command);
            SendCommand(command, command->base + command->unlock1, 0x80);
            UnlockAmd(command);
            SendCommand(command, command->address, 0x30);
        }
        result = WaitForReady(command, command->address, BusWidth(command) == 1 ? 0xff : 0xffff);
        RestoreReadArray(command);
        if(!result) {
            for(uint32_t i = 0; i < command->length; ++i) {
                if(BYTE(command->address + i) != 0xff) {
                    result = FLASH_ENGINE_VERIFY;
                    break;
                }
                ++command->completed;
            }
        }
    } else if(command->operation == FLASH_ENGINE_PROGRAM) {
        while(command->completed < command->length) {
            uint32_t position = command->address + command->completed;
            uint32_t address = BusWidth(command) == 2 ? position & ~1u : position;
            uint16_t old = ReadBus(command, address), value = old;
            uint32_t count = 1;
            uint8_t first = BYTE(command->source + command->completed);
            if(BusWidth(command) == 1) {
                value = first;
            } else if(position & 1) {
                value = (old & 0xff00) | first;
            } else {
                value = (old & 0xff) | ((uint16_t)first << 8);
                if(command->length - command->completed >= 2) {
                    value = (value & 0xff00) | BYTE(command->source + command->completed + 1);
                    count = 2;
                }
            }
            if((old & value) != value) {
                result = FLASH_ENGINE_BITS;
                break;
            }
            if(old != value) {
                if(command->family == FLASH_ENGINE_INTEL) {
                    SendCommand(command, command->base, 0x50);
                    SendCommand(command, address, 0x40);
                    WriteBus(command, address, value);
                    SendCommand(command, command->base, 0x70);
                } else {
                    UnlockAmd(command);
                    SendCommand(command, command->base + command->unlock1, 0xa0);
                    WriteBus(command, address, value);
                }
                result = WaitForReady(command, address, value);
                RestoreReadArray(command);
                if(result) {
                    break;
                }
                if(ReadBus(command, address) != value) {
                    result = FLASH_ENGINE_VERIFY;
                    break;
                }
            }
            command->completed += count;
        }
    } else {
        result = FLASH_ENGINE_RANGE;
    }
#ifndef FLASH_RECOVERY_ONLY
    if(command->operation == FLASH_ENGINE_IDENTIFY || command->operation == FLASH_ENGINE_QUERY) {
        ResetBoth(command);
    } else
#endif
        RestoreReadArray(command);
    WORD(0xfffff110u) = chipSelect;
#ifdef FLASH_ENGINE_TEST
    FlashTestSR = savedStatus;
#else
    __asm__ volatile("move.w %0,%%sr" ::"d"(savedStatus) : "cc", "memory");
#endif
    return result ? result : command->late ? FLASH_ENGINE_LATE : 0;
}
