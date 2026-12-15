#include "Codec.h"

static int Huffman(const uint8_t* data, unsigned size, uint8_t* out, unsigned length) {
    if(size < 256) {
        return -1;
    }
    uint16_t counts[16], first[16], start[16], next[16], fast[256];
    uint8_t symbols[256];
    for(unsigned i = 0; i < 16; ++i) {
        counts[i] = first[i] = start[i] = next[i] = 0;
    }
    for(unsigned i = 0; i < 256; ++i) {
        if(data[i] > 15) {
            return -1;
        }
        if(data[i]) {
            ++counts[data[i]];
        }
        fast[i] = 0;
    }
    int remaining = 1;
    unsigned code = 0, total = 0;
    for(unsigned width = 1; width < 16; ++width) {
        remaining = (remaining << 1) - counts[width];
        if(remaining < 0) {
            return -1;
        }
        code = (code + counts[width - 1]) << 1;
        first[width] = code;
        start[width] = next[width] = total;
        total += counts[width];
    }
    for(unsigned i = 0; i < 256; ++i) {
        if(data[i]) {
            symbols[next[data[i]]++] = i;
        }
    }
    for(unsigned width = 1; width <= 8; ++width) {
        for(unsigned j = 0; j < counts[width]; ++j) {
            unsigned base = (first[width] + j) << (8 - width), copies = 1u << (8 - width);
            uint16_t entry = (width << 8) | symbols[start[width] + j];
            for(unsigned k = 0; k < copies; ++k) {
                fast[base + k] = entry;
            }
        }
    }
    unsigned p = 256, bits = 0;
    uint16_t buffer = 0;
    for(unsigned i = 0; i < length; ++i) {
        /* Keep unconsumed bits in the low end of a 16-bit reservoir. Refill
         * once per input byte instead of reconstructing an overlapping word
         * and a global bit index for every output symbol. */
        if(bits < 8 && p < size) {
            buffer = (uint16_t)(buffer << 8) | data[p++];
            bits += 8;
        }
        if(bits >= 8) {
            unsigned entry = fast[(buffer >> (bits - 8)) & 255];
            if(entry) {
                out[i] = entry;
                bits -= entry >> 8;
                continue;
            }
        }
        unsigned value = 0, found = 0;
        for(unsigned width = 1; width < 16; ++width) {
            if(!bits) {
                if(p == size) {
                    return -1;
                }
                buffer = data[p++];
                bits = 8;
            }
            value = (value << 1) | ((buffer >> --bits) & 1);
            if(value >= first[width] && value - first[width] < counts[width]) {
                out[i] = symbols[start[width] + value - first[width]];
                found = 1;
                break;
            }
        }
        if(!found) {
            return -1;
        }
    }
    return p - (bits >> 3) == size ? 0 : -1;
}

static int Extended(const uint8_t* data, unsigned size, unsigned* position, unsigned* value,
                    unsigned limit) {
    unsigned next;
    do {
        if(*position >= size) {
            return -1;
        }
        next = data[(*position)++];
        if(next > limit || *value > limit - next) {
            return -1;
        }
        *value += next;
    } while(next == 255);
    return 0;
}

int CodecDecode(unsigned codec, const uint8_t* data, unsigned size, uint8_t* out, unsigned length) {
    if(length > 32768 || size > 65536 || codec >= CODEC_COUNT) {
        return -1;
    }
    unsigned p = 0, n = 0;
    if(codec == CODEC_HUFFMAN) {
        return Huffman(data, size, out, length);
    }
    if(codec == CODEC_RAW) {
        if(size != length) {
            return -1;
        }
        while(n < length) {
            out[n] = data[n];
            ++n;
        }
        return 0;
    }
    while(p < size && n < length) {
        unsigned flags = data[p++];
        if(codec == CODEC_RLE) {
            unsigned run = flags < 128 ? flags + 1 : flags - 128 + 3;
            if(run > length - n) {
                return -1;
            }
            if(flags < 128) {
                if(run > size - p) {
                    return -1;
                }
                while(run--) {
                    out[n++] = data[p++];
                }
            } else {
                if(p == size) {
                    return -1;
                }
                uint8_t byte = data[p++];
                while(run--) {
                    out[n++] = byte;
                }
            }
        } else if(codec == CODEC_LZ4_2K) {
            unsigned literals = flags >> 4;
            if(literals == 15 && Extended(data, size, &p, &literals, length - n)) {
                return -1;
            }
            if(literals > length - n || literals > size - p) {
                return -1;
            }
            while(literals--) {
                out[n++] = data[p++];
            }
            if(p == size) {
                break;
            }
            if(size - p < 2) {
                return -1;
            }
            unsigned distance = data[p] | ((unsigned)data[p + 1] << 8), match = (flags & 15) + 4;
            p += 2;
            if(!distance || distance > n) {
                return -1;
            }
            if((flags & 15) == 15 && Extended(data, size, &p, &match, length - n)) {
                return -1;
            }
            if(match > length - n) {
                return -1;
            }
            while(match--) {
                out[n] = out[n - distance];
                ++n;
            }
        } else {
            unsigned bits = codec == CODEC_LZSS_1K ? 6 : codec == CODEC_LZSS_2K ? 5 : 4;
            for(unsigned slot = 0; slot < 8 && n < length; ++slot) {
                if(flags & (0x80u >> slot)) {
                    if(size - p < 2) {
                        return -1;
                    }
                    unsigned pair = ((unsigned)data[p] << 8) | data[p + 1];
                    p += 2;
                    unsigned distance = (pair >> bits) + 1, match = (pair & ((1u << bits) - 1)) + 3;
                    if(distance > n || match > length - n) {
                        return -1;
                    }
                    while(match--) {
                        out[n] = out[n - distance];
                        ++n;
                    }
                } else {
                    if(p == size) {
                        return -1;
                    }
                    out[n++] = data[p++];
                }
            }
        }
    }
    /* Empty LZ4 block is represented by a single zero token. */
    if(!length && codec == CODEC_LZ4_2K && size == 1 && !data[0]) {
        return 0;
    }
    return p == size && n == length ? 0 : -1;
}
