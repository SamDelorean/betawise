#include "Codec.h"

typedef struct {
    uint8_t* output;
    uint32_t used;
} Output;

static void Sink(void* context, uint8_t byte) {
    Output* out = context;
    if(out->output) {
        out->output[out->used] = byte;
    }
    ++out->used;
}

/* Disposable MAME-only entry. Source and output deliberately overwrite an
 * empty fixture's file arena; never return to the OS or use a saved session. */
__attribute__((section(".entry"))) void TargetEntry(void) {
    volatile uint32_t* request = (volatile uint32_t*)0x1f200;
    Output count = {0, 0}, write = {(uint8_t*)0x11000, 0};
    *(volatile uint32_t*)0x1f008 = 1;
    CodecEncode(request[0], (const uint8_t*)0x8000, request[1], Sink, &count);
    *(volatile uint32_t*)0x1f008 = 2;
    CodecEncode(request[0], (const uint8_t*)0x8000, request[1], Sink, &write);
    request[2] = count.used;
    request[3] = write.used;
    *(volatile uint32_t*)0x1f008 = 3;
    request[4] =
        CodecDecode(request[0], (const uint8_t*)0x11000, write.used, (uint8_t*)0x8000, request[1]);
    *(volatile uint32_t*)0x1f008 = 4;
    for(;;) {
        __asm__ volatile("nop");
    }
}
