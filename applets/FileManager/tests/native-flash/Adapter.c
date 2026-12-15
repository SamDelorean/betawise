#include "os3k.h"
#include "Manifest.h"
/* Linked only into the disposable FileManager test variant. No normal command
 * or AppletSendMessage service exposes this in a published applet. */
static const uint8_t NativeDriverBytes[] = {
#include "Driver.inc"
};

static uint32_t Crc(const volatile uint8_t* p, uint32_t n) {
    uint32_t crc = 0xFFFFFFFF;
    while(n--) {
        crc ^= *p++;
        for(unsigned i = 0; i < 8; ++i) {
            crc = (crc >> 1) ^ ((0 - (crc & 1)) & 0xEDB88320);
        }
    }
    return ~crc;
}

void NativeFlashPrototypeDispatch(uint32_t param, uint32_t* status) {
    volatile uint32_t* mail = (volatile uint32_t*)0x1F200;
    if(param != 0x1F200 || mail[0] != 0x4E465031) {
        *status = 0xE100;
        return;
    }
    /* Runtime body checks supplement the harness's whole-ROM hash and caller
     * audit. Unknown code never gets an authorization cookie. */
    if(Crc((const volatile uint8_t*)ROM_PROGRAM, ROM_CODE_LENGTH) != ROM_CODE_CRC) {
        mail[5] = *status = 0xE101;
        mail[3] = 5;
        return;
    }
    for(unsigned i = 0; i < sizeof NativeDriverBytes; ++i) {
        *(volatile uint8_t*)(0x24000 + i) = NativeDriverBytes[i];
    }
    *status = ((uint32_t(*)(void))0x24000)();
}
