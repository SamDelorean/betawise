#include "Codec.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t* output;
    unsigned used;
} Output;

static void Sink(void* context, uint8_t byte) {
    Output* out = context;
    if(out->output) {
        out->output[out->used] = byte;
    }
    ++out->used;
}

int main(int argc, char** argv) {
    assert(argc == 5);
    FILE* f = fopen(argv[1], "rb");
    assert(f);
    assert(!fseek(f, 0, SEEK_END));
    long length = ftell(f);
    assert(length >= 0 && length <= 32768);
    rewind(f);
    uint8_t* source = malloc(length + 1);
    uint8_t* output = malloc(length * 2 + 1024);
    assert(source && output);
    assert(fread(source, 1, length, f) == (unsigned)length);
    fclose(f);
    unsigned codec = atoi(argv[3]);
    Output count = {NULL, 0}, write = {output, 0};
    CodecEncode(codec, source, length, Sink, &count);
    CodecEncode(codec, source, length, Sink, &write);
    assert(count.used == write.used);
    uint8_t* decoded = malloc(length + 16);
    assert(decoded);
    assert(!CodecDecode(codec, output, write.used, decoded, length));
    assert(!memcmp(decoded, source, length));
    /* Truncation and mutation checks exercise the bounded reader, without
     * assuming every corrupt stream must fail (the archive supplies CRC). */
    memset(decoded + length, 0xa5, 16);
    for(unsigned test = 0; test < 32 && length && write.used; ++test) {
        unsigned cut = (unsigned)(((uint64_t)test * write.used) / 32);
        assert(CodecDecode(codec, output, cut, decoded, length) < 0);
        unsigned position = (test * 7919u) % write.used;
        uint8_t old = output[position];
        output[position] ^= (test * 17u + 1) | 1;
        (void)CodecDecode(codec, output, write.used, decoded, length);
        output[position] = old;
        for(unsigned k = 0; k < 16; ++k) {
            assert(decoded[length + k] == 0xa5);
        }
    }
    free(decoded);
    f = fopen(argv[2], "wb");
    assert(f);
    assert(fwrite(output, 1, write.used, f) == write.used);
    fclose(f);
    /* Determinism is checked byte-for-byte by the independent Python driver. */
    printf("%u\n", write.used);
    free(source);
    free(output);
    return 0;
}
