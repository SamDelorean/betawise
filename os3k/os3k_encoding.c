#include "os3k_encoding.h"

/* Unicode values for 80..9F. Zero marks an undefined byte. */
static const uint16_t g_extended[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

int16_t Windows1252FromUnicode(uint32_t code) {
    if(code < 0x80 || (code >= 0xA0 && code <= 0xFF)) return code;
    for(unsigned i = 0; i < 32; ++i) {
        if(g_extended[i] == code) return 0x80 + i;
    }
    return -1;
}

uint8_t Windows1252ToUtf8(uint8_t byte, uint8_t bytes[3]) {
    uint16_t code = byte;
    if(byte >= 0x80 && byte < 0xA0) {
        code = g_extended[byte - 0x80];
        if(!code) return 0;
    }
    if(code < 0x80) {
        bytes[0] = code;
        return 1;
    }
    if(code < 0x800) {
        bytes[0] = 0xC0 | (code >> 6);
        bytes[1] = 0x80 | (code & 63);
        return 2;
    }
    bytes[0] = 0xE0 | (code >> 12);
    bytes[1] = 0x80 | ((code >> 6) & 63);
    bytes[2] = 0x80 | (code & 63);
    return 3;
}

int32_t Utf8DecodeByte(Utf8Decoder_t* decoder, uint8_t byte) {
    if(decoder->remaining) {
        if((byte & 0xC0) != 0x80) {
            decoder->remaining = 0;
            return UTF8_INVALID;
        }
        decoder->code = (decoder->code << 6) | (byte & 63);
        if(--decoder->remaining) return UTF8_INCOMPLETE;
        uint32_t code = decoder->code;
        if(code < decoder->minimum || code > 0x10FFFF ||
           (code >= 0xD800 && code <= 0xDFFF)) return UTF8_INVALID;
        return code;
    }
    if(byte < 0x80) return byte;
    if(byte < 0xC2 || byte > 0xF4) return UTF8_INVALID;
    if(byte < 0xE0) {
        decoder->remaining = 1;
        decoder->minimum = 0x80;
        decoder->code = byte & 31;
    } else if(byte < 0xF0) {
        decoder->remaining = 2;
        decoder->minimum = 0x800;
        decoder->code = byte & 15;
    } else {
        decoder->remaining = 3;
        decoder->minimum = 0x10000;
        decoder->code = byte & 7;
    }
    return UTF8_INCOMPLETE;
}
