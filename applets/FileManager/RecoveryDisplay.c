#include "RecoveryDisplay.h"
#define BYTE(a) (*(volatile uint8_t*)(uintptr_t)(a))

static void Delay(unsigned count) {
    while(count--) {
        __asm__ volatile("nop" ::: "memory");
    }
}

static void WriteLcdNibble(unsigned chip, uint8_t value) {
    BYTE(0xfffff411) = value;
    BYTE(0xfffff411) = value | (0x40u << chip);
    BYTE(0xfffff411) = value;
}

static void WriteLcdByte(unsigned chip, uint8_t value, bool data) {
    uint8_t rs = data ? 0x20 : 0;
    WriteLcdNibble(chip, (value >> 4) | rs);
    WriteLcdNibble(chip, (value & 15) | rs);
    Delay(100);
}

static void DrawAs3000Line(unsigned chip, uint8_t row, const char* text) {
    WriteLcdByte(chip, row ? 0xc0 : 0x80, false);
    while(*text) {
        WriteLcdByte(chip, *text++, true);
    }
}

static void SendNeoCommand(uint32_t port, uint8_t value) {
    BYTE(port) = value;
}

static void SelectNeoPage(uint32_t port, uint8_t page) {
    SendNeoCommand(port, 0xb0 | page);
    SendNeoCommand(port, 0x10);
    SendNeoCommand(port, 0);
}

static void DrawNeoText(uint8_t page, const char* text) {
    static const char letters[] = " CDEFGINORTUV";
    static const uint8_t font[][5] = {{0, 0, 0, 0, 0},
                                      {0x3e, 0x41, 0x41, 0x41, 0x22},
                                      {0x7f, 0x41, 0x41, 0x22, 0x1c},
                                      {0x7f, 0x49, 0x49, 0x49, 0x41},
                                      {0x7f, 9, 9, 9, 1},
                                      {0x3e, 0x41, 0x49, 0x49, 0x3a},
                                      {0, 0x41, 0x7f, 0x41, 0},
                                      {0x7f, 4, 8, 0x10, 0x7f},
                                      {0x3e, 0x41, 0x41, 0x41, 0x3e},
                                      {0x7f, 9, 0x19, 0x29, 0x46},
                                      {1, 1, 0x7f, 1, 1},
                                      {0x3f, 0x40, 0x40, 0x40, 0x3f},
                                      {0x1f, 0x20, 0x40, 0x20, 0x1f}};
    uint32_t port = 0x1008000;
    SelectNeoPage(port, page);
    for(unsigned i = 0; i < 8; ++i) {
        BYTE(port + 1) = 0;
    }
    while(*text) {
        unsigned index = 0;
        while(letters[index] && letters[index] != *text) {
            ++index;
        }
        if(!letters[index]) {
            index = 0;
        }
        for(unsigned i = 0; i < 5; ++i) {
            BYTE(port + 1) = font[index][i];
        }
        BYTE(port + 1) = 0;
        ++text;
    }
}

void RecoveryDisplay(uint32_t ramEnd, uint32_t done, uint32_t total, bool initialize) {
    if(!total || done > total) {
        return;
    }
    if(ramEnd == 0x40000) {
        if(initialize) {
            BYTE(0xfffff410) = 255;
            BYTE(0xfffff413) = 255;
            Delay(12000);
            for(unsigned chip = 0; chip < 2; ++chip) {
                WriteLcdNibble(chip, 3);
                Delay(6000);
                WriteLcdNibble(chip, 3);
                Delay(1200);
                WriteLcdNibble(chip, 3);
                Delay(1200);
                WriteLcdNibble(chip, 2);
                Delay(1200);
                WriteLcdByte(chip, 0x28, false);
                WriteLcdByte(chip, 0xc, false);
                WriteLcdByte(chip, 6, false);
                WriteLcdByte(chip, 1, false);
                Delay(2000);
            }
            DrawAs3000Line(0, 0, "Recovering files");
            DrawAs3000Line(0, 1, "Do not turn off or remove batteries");
            DrawAs3000Line(1, 0, "Apps restart; files are kept");
        }
        WriteLcdByte(1, 0xc0, false);
        WriteLcdByte(1, '[', true);
        uint32_t threshold = 0, numerator = done * 38;
        for(unsigned i = 0; i < 38; ++i) {
            WriteLcdByte(1, threshold < numerator ? '#' : ' ', true);
            threshold += total;
        }
        WriteLcdByte(1, ']', true);
    } else if(ramEnd == 0x80000) {
        if(initialize) {
            for(unsigned chip = 0; chip < 2; ++chip) {
                uint32_t port = chip ? 0x1000000 : 0x1008000;
                SendNeoCommand(port, 0xa0);
                SendNeoCommand(port, 0xc0);
                SendNeoCommand(port, 0x40);
                SendNeoCommand(port, 0xa6);
                SendNeoCommand(port, 0xa4);
                SendNeoCommand(port, 0xaf);
                for(unsigned page = 0; page < 8; ++page) {
                    SelectNeoPage(port, page);
                    for(unsigned col = 0; col < 132; ++col) {
                        BYTE(port + 1) = 0;
                    }
                }
            }
            DrawNeoText(1, "RECOVERING");
            DrawNeoText(2, "DO NOT TURN OFF");
        }
        uint32_t threshold = 0, numerator = done * 244;
        for(unsigned chip = 0; chip < 2; ++chip) {
            uint32_t port = chip ? 0x1000000 : 0x1008000;
            SelectNeoPage(port, 4);
            for(unsigned col = 0; col < 132; ++col) {
                unsigned x = chip * 132 + col;
                uint8_t byte = 0;
                if(x == 8 || x == 255) {
                    byte = 255;
                } else if(x > 8 && x < 255) {
                    byte = 0x81;
                    if(x >= 10 && x < 254) {
                        if(threshold < numerator) {
                            byte = 255;
                        }
                        threshold += total;
                    }
                }
                BYTE(port + 1) = byte;
            }
        }
    }
}
