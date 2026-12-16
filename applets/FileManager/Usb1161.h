#ifndef FILE_MANAGER_USB_1161_H
#define FILE_MANAGER_USB_1161_H

/* ISP1161A device port. The foreground owns both ports while native
 * IRQ5 is masked. Commands and little-endian FIFO data use word cycles. */
#define DC_COMMAND USB(6)
#define DC_DATA USB(4)
#define PORT_F (*(volatile uint8_t*)0xfffff409u)
enum {
    DcInterrupt = 0x40,
    DcFull = 0x20,
    DcSetup = 4,
    DcOverwrite = 8,
    DcSoftwareReset = 0xf6,
    DcEnable = 0x80,
    DcConnectInterrupts = 9,
    DcReset = 1,
    DcMode = 0xb8,
    DcAddress = 0xb6,
    DcClear = 0x70,
    DcUnstall = 0x80,
    DcStatus = 0x50,
    DcImage = 0xd0,
    DcPacket = 64
};

static uint8_t DcIndex(uint8_t endpoint) {
    /* EP0 OUT/IN, bulk IN 2, bulk OUT 1, event IN 3. */
    static const uint8_t indices[] = {0, 1, 3, 2, 0, 4};
    return indices[endpoint - 2];
}

static void DcWrite(uint16_t command, uint16_t value) {
    DC_COMMAND = command;
    DC_DATA = value;
}

static uint16_t DcRead(uint16_t command) {
    DC_COMMAND = command;
    return DC_DATA;
}

static bool DcPresent(void) {
    return (DcRead(0xb5) >> 8) == 0x61;
}

static void DcConfigure(bool configured) {
    /* Write all sixteen entries in order to commit SRAM allocation. */
    for(unsigned i = 0; i < 16; ++i) {
        bool enabled = i < 2 || (configured && i < 5);
        bool input = i == 1 || i == 3 || i == 4;
        DcWrite(0x20 + i, enabled ? (input ? 0xc3 : 0x83) : 0);
    }
}

static void DcResetBus(void) {
    DcConfigure(false);
    DcWrite(DcAddress, DcEnable);
    /* PWROFF set, active-low level INT2 for the PF6 polling loop. */
    DcWrite(0xba, (DcRead(0xbb) & ~3u) | 4);
    /* Only bus reset needs an interrupt. FIFO state is level-polled. */
    DcWrite(0xc2, DcReset);
    DC_DATA = 0;
    DcWrite(DcMode, DcConnectInterrupts);
}

static uint16_t DcPoll(void) {
    if(PORT_F & DcInterrupt) {
        return 0;
    }
    uint16_t flags = DcRead(0xc0);
    (void)DC_DATA; /* High word acknowledges the snapshot. */
    return flags & DcReset ? 0x4000 : 0;
}

static uint8_t DcReceive(uint8_t endpoint, uint8_t* bytes) {
    uint8_t index = DcIndex(endpoint);
    uint16_t length = DcRead(0x10 | index);
    if(length > DcPacket) {
        length = 0;
    }
    for(unsigned i = 0; i < length; i += 2) {
        uint16_t word = DC_DATA;
        bytes[i] = word;
        if(i + 1 < length) {
            bytes[i + 1] = word >> 8;
        }
    }
    if(index == 0) {
        uint16_t status = DcRead(DcStatus);
        if(status & DcOverwrite) {
            /* A replacement SETUP arrived during the read. Leave it queued. */
            return 0;
        }
        if(status & DcSetup) {
            DC_COMMAND = 0xf4;
        }
    }
    DC_COMMAND = DcClear | index;
    return length;
}

static void DcTransmit(uint8_t endpoint, const uint8_t* bytes, uint8_t count) {
    uint8_t index = DcIndex(endpoint);
    DcWrite(index, count);
    for(unsigned i = 0; i < count; i += 2) {
        uint16_t word = bytes[i];
        if(i + 1 < count) {
            word |= (uint16_t)bytes[i + 1] << 8;
        }
        DC_DATA = word;
    }
    DC_COMMAND = 0x60 | index;
}
#endif
