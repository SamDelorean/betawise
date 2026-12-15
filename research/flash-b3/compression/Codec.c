#include "Codec.h"

static void Raw(const uint8_t* data, unsigned length, CodecSink sink, void* context) {
    for(unsigned i = 0; i < length; ++i) {
        sink(context, data[i]);
    }
}

/* PackBits-style private framing: control 0..127 = 1..128 literal bytes;
 * control 128..255 = 3..130 repetitions of the following byte. */
static void Rle(const uint8_t* data, unsigned length, CodecSink sink, void* context) {
    unsigned i = 0;
    while(i < length) {
        unsigned run = 1;
        while(run < 130 && i + run < length && data[i + run] == data[i]) {
            ++run;
        }
        if(run >= 3) {
            sink(context, 128 + run - 3);
            sink(context, data[i]);
            i += run;
            continue;
        }
        unsigned first = i++;
        while(i < length && i - first < 128) {
            if(i + 2 < length && data[i] == data[i + 1] && data[i] == data[i + 2]) {
                break;
            }
            ++i;
        }
        sink(context, i - first - 1);
        Raw(data + first, i - first, sink, context);
    }
}

static unsigned Hash(const uint8_t* p, unsigned mask) {
    /* Shifts/XOR avoid a 68000 multiply in the hot index-update path. */
    uint16_t hash = p[0];
    hash = (uint16_t)((hash << 5) + hash) ^ p[1];
    hash = (uint16_t)((hash << 5) + hash) ^ p[2];
    return (hash ^ (hash >> 10)) & mask;
}

/* LZSS private framing: MSB-first control byte per eight tokens, then literal
 * bytes or big-endian pairs. Pair = (distance-1)<<lengthBits | (length-3).
 * No end marker; the enclosing block supplies encoded and decoded lengths.
 * This engine uses one previous position per hash bucket, no chains. */
static void Lzss(const uint8_t* data, unsigned length, CodecSink sink, void* context,
                 uint16_t* heads, unsigned buckets, unsigned distanceBits) {
    unsigned lengthBits = 16 - distanceBits, maximum = (1u << lengthBits) + 2;
    unsigned window = 1u << distanceBits;
    for(unsigned i = 0; i < buckets; ++i) {
        heads[i] = 0;
    }
    unsigned i = 0;
    while(i < length) {
        uint8_t group[16];
        unsigned used = 0, flags = 0;
        for(unsigned slot = 0; slot < 8 && i < length; ++slot) {
            unsigned best = 0, distance = 0;
            if(i + 2 < length) {
                unsigned previous = heads[Hash(data + i, buckets - 1)];
                if(previous) {
                    unsigned j = previous - 1;
                    if(i - j <= window) {
                        while(best < maximum && i + best < length &&
                              data[j + best] == data[i + best]) {
                            ++best;
                        }
                        distance = i - j;
                    }
                }
            }
            unsigned advance = 1;
            if(best >= 3) {
                unsigned pair = ((distance - 1) << lengthBits) | (best - 3);
                flags |= 0x80u >> slot;
                group[used++] = pair >> 8;
                group[used++] = pair;
                advance = best;
            } else {
                group[used++] = data[i];
            }
            for(unsigned k = 0; k < advance; ++k) {
                if(i + 2 < length) {
                    heads[Hash(data + i, buckets - 1)] = i + 1;
                }
                ++i;
            }
        }
        sink(context, flags);
        Raw(group, used, sink, context);
    }
}

/* Separate frames mean selecting a small index does not reserve the largest
 * index. Workspace exists only on the calling thread's stack during encoding. */
static __attribute__((noinline)) void Lz1(const uint8_t* d, unsigned n, CodecSink s, void* c) {
    uint16_t heads[512];
    Lzss(d, n, s, c, heads, 512, 10);
}

static __attribute__((noinline)) void Lz2(const uint8_t* d, unsigned n, CodecSink s, void* c) {
    uint16_t heads[1024];
    Lzss(d, n, s, c, heads, 1024, 11);
}

static __attribute__((noinline)) void Lz4(const uint8_t* d, unsigned n, CodecSink s, void* c) {
    uint16_t heads[2048];
    Lzss(d, n, s, c, heads, 2048, 12);
}

static void Extra(unsigned value, CodecSink sink, void* context) {
    while(value >= 255) {
        sink(context, 255);
        value -= 255;
    }
    sink(context, value);
}

/* Standard LZ4 block framing with a deliberately bounded 4 KiB search window
 * and a 2 KiB direct hash index. Source is already in RAM. Last five bytes
 * remain literals and the last match starts at least 12 bytes before EOF. */
static __attribute__((noinline)) void Lz4Block(const uint8_t* data, unsigned length, CodecSink sink,
                                               void* context) {
    uint16_t heads[1024];
    for(unsigned h = 0; h < 1024; ++h) {
        heads[h] = 0;
    }
    unsigned i = 0, anchor = 0;
    while(i + 12 <= length) {
        unsigned hash = Hash(data + i, 1023), previous = heads[hash], match = 0, distance = 0;
        if(previous) {
            unsigned j = previous - 1;
            if(i - j <= 4096) {
                while(i + match < length - 5 && data[j + match] == data[i + match]) {
                    ++match;
                }
                distance = i - j;
            }
        }
        if(match >= 4) {
            unsigned literals = i - anchor, m = match - 4;
            sink(context, ((literals < 15 ? literals : 15) << 4) | (m < 15 ? m : 15));
            if(literals >= 15) {
                Extra(literals - 15, sink, context);
            }
            Raw(data + anchor, literals, sink, context);
            sink(context, distance);
            sink(context, distance >> 8);
            if(m >= 15) {
                Extra(m - 15, sink, context);
            }
            for(unsigned k = 0; k < match; ++k) {
                heads[Hash(data + i, 1023)] = i + 1;
                ++i;
            }
            anchor = i;
        } else {
            heads[hash] = i + 1;
            ++i;
        }
    }
    unsigned literals = length - anchor;
    sink(context, (literals < 15 ? literals : 15) << 4);
    if(literals >= 15) {
        Extra(literals - 15, sink, context);
    }
    Raw(data + anchor, literals, sink, context);
}

/* Independent canonical Huffman experiment. Header = 256 code-length bytes.
 * Build a tree by bounded linear selection, then canonical codes. If a depth
 * exceeds 15, use an eight-bit code for every symbol (valid but no savings).
 * This is deliberately simple, not an optimal length-limited tree builder. */
static __attribute__((noinline)) void Huffman(const uint8_t* data, unsigned length, CodecSink sink,
                                              void* context) {
    uint16_t frequency[511], parent[511], codes[256];
    uint8_t lengths[256];
    uint16_t counts[16], next[16];
    for(unsigned i = 0; i < 511; ++i) {
        frequency[i] = 0;
        parent[i] = 0xffff;
    }
    for(unsigned i = 0; i < length; ++i) {
        ++frequency[data[i]];
    }
    unsigned nodes = 256;
    for(;;) {
        unsigned a = 511, b = 511;
        for(unsigned i = 0; i < nodes; ++i) {
            if(frequency[i] && parent[i] == 0xffff) {
                if(a == 511 || frequency[i] < frequency[a]) {
                    b = a;
                    a = i;
                } else if(b == 511 || frequency[i] < frequency[b]) {
                    b = i;
                }
            }
        }
        if(b == 511) {
            break;
        }
        frequency[nodes] = frequency[a] + frequency[b];
        parent[a] = parent[b] = nodes++;
    }
    unsigned fallback = 0;
    for(unsigned i = 0; i < 256; ++i) {
        unsigned depth = 0, j = i;
        if(frequency[i]) {
            while(parent[j] != 0xffff) {
                ++depth;
                j = parent[j];
            }
            if(!depth) {
                depth = 1;
            }
        }
        if(depth > 15) {
            fallback = 1;
        }
        lengths[i] = depth;
    }
    for(unsigned i = 0; i < 16; ++i) {
        counts[i] = next[i] = 0;
    }
    for(unsigned i = 0; i < 256; ++i) {
        if(fallback) {
            lengths[i] = 8;
        }
        if(lengths[i]) {
            ++counts[lengths[i]];
        }
    }
    unsigned code = 0;
    for(unsigned i = 1; i < 16; ++i) {
        code = (code + counts[i - 1]) << 1;
        next[i] = code;
    }
    for(unsigned i = 0; i < 256; ++i) {
        codes[i] = next[lengths[i]]++;
        sink(context, lengths[i]);
    }
    unsigned pending = 0, bits = 0;
    for(unsigned i = 0; i < length; ++i) {
        unsigned symbol = data[i], width = lengths[symbol];
        for(unsigned bit = width; bit; --bit) {
            pending = (pending << 1) | ((codes[symbol] >> (bit - 1)) & 1);
            if(++bits == 8) {
                sink(context, pending);
                pending = bits = 0;
            }
        }
    }
    if(bits) {
        sink(context, pending << (8 - bits));
    }
}

void CodecEncode(unsigned codec, const uint8_t* data, unsigned length, CodecSink sink,
                 void* context) {
    if(length > 32768) {
        return;
    }
    switch(codec) {
        case CODEC_RLE:
            Rle(data, length, sink, context);
            break;
        case CODEC_LZSS_1K:
            Lz1(data, length, sink, context);
            break;
        case CODEC_LZSS_2K:
            Lz2(data, length, sink, context);
            break;
        case CODEC_LZSS_4K:
            Lz4(data, length, sink, context);
            break;
        case CODEC_HUFFMAN:
            Huffman(data, length, sink, context);
            break;
        case CODEC_LZ4_2K:
            Lz4Block(data, length, sink, context);
            break;
        default:
            Raw(data, length, sink, context);
            break;
    }
}
