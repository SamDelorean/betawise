#ifndef ARCHIVE_CODEC_PROTOTYPE_H
#define ARCHIVE_CODEC_PROTOTYPE_H
#include <stdint.h>
/* Private research formats, not a production archive ABI. Each independent
 * block is at most 32768 bytes. Caller supplies source and output/count sink.
 * No heap, writable globals, retained applet RAM or file-sized output buffer. */
typedef void (*CodecSink)(void*, uint8_t);

enum {
    CODEC_RAW,
    CODEC_RLE,
    CODEC_LZSS_1K,
    CODEC_LZSS_2K,
    CODEC_LZSS_4K,
    CODEC_HUFFMAN,
    CODEC_LZ4_2K,
    CODEC_COUNT
};

void CodecEncode(unsigned codec, const uint8_t* data, unsigned length, CodecSink sink,
                 void* context);
/* Exact-size, bounded decoder. Destination doubles as LZ history. */
int CodecDecode(unsigned codec, const uint8_t* data, unsigned encodedLength, uint8_t* output,
                unsigned outputLength);
#endif
