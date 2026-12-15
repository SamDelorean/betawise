#include "ArchiveCodec.h"
#include "UsbFiles.h"

static __attribute__((noinline)) bool BuildHuffmanCodes(uint32_t source, uint32_t length,
                                                        ArchiveEncoding* encoding) {
    enum { MAX_TREE_NODES = 511, NO_PARENT = 65535 };

    uint32_t weights[MAX_TREE_NODES];
    uint16_t parent[MAX_TREE_NODES];
    for(unsigned i = 0; i < MAX_TREE_NODES; ++i) {
        weights[i] = 0;
        parent[i] = NO_PARENT;
    }
    uint32_t crc = 0xffffffff;
    for(uint32_t i = 0; i < length; ++i) {
        uint8_t byte = UsbFilesMemoryByte(source + i);
        ++weights[byte];
        crc = ArchiveCRCByte(crc, byte);
    }
    encoding->checksum = ~crc;
    unsigned present = 0, last = 0;
    for(unsigned i = 0; i < 256; ++i) {
        encoding->lengths[i] = 0;
        encoding->codes[i] = 0;
        if(weights[i]) {
            ++present;
            last = i;
        }
    }
    if(!present) {
        return false;
    }
    if(present == 1) {
        encoding->lengths[last] = 1;
    } else {
        unsigned nodes = 256;
        while(present > 1) {
            unsigned lightest = MAX_TREE_NODES, secondLightest = MAX_TREE_NODES;
            for(unsigned i = 0; i < nodes; ++i) {
                if(weights[i] && parent[i] == NO_PARENT) {
                    if(lightest == MAX_TREE_NODES || weights[i] < weights[lightest]) {
                        secondLightest = lightest;
                        lightest = i;
                    } else if(secondLightest == MAX_TREE_NODES ||
                              weights[i] < weights[secondLightest]) {
                        secondLightest = i;
                    }
                }
            }
            if(lightest == MAX_TREE_NODES || secondLightest == MAX_TREE_NODES ||
               nodes >= MAX_TREE_NODES) {
                return false;
            }
            weights[nodes] = weights[lightest] + weights[secondLightest];
            parent[lightest] = parent[secondLightest] = nodes++;
            --present;
        }
        for(unsigned i = 0; i < 256; ++i) {
            if(weights[i]) {
                unsigned n = i, width = 0;
                while(parent[n] != NO_PARENT) {
                    n = parent[n];
                    if(++width > 15) {
                        return false;
                    }
                }
                encoding->lengths[i] = width;
            }
        }
    }
    uint16_t counts[16] = {0}, next[16] = {0};
    unsigned code = 0;
    for(unsigned i = 0; i < 256; ++i) {
        if(encoding->lengths[i]) {
            ++counts[encoding->lengths[i]];
        }
    }
    for(unsigned bitLength = 1; bitLength < 16; ++bitLength) {
        code = (code + counts[bitLength - 1]) << 1;
        next[bitLength] = code;
    }
    for(unsigned i = 0; i < 256; ++i) {
        if(encoding->lengths[i]) {
            encoding->codes[i] = next[encoding->lengths[i]]++;
        }
    }
    return true;
}

bool ArchiveCodecEmit(uint32_t source, uint32_t length, const ArchiveEncoding* encoding,
                      ArchiveSink sink, void* context) {
    if(!encoding || !sink || length > 0x80000 ||
       (length && (source < 0x400 || source > 0x80000 - length))) {
        return false;
    }
    if(encoding->codec == ARCHIVE_RAW) {
        for(uint32_t i = 0; i < length; ++i) {
            if(!sink(context, UsbFilesMemoryByte(source + i))) {
                return false;
            }
        }
        return true;
    }
    if(encoding->codec != ARCHIVE_HUFFMAN) {
        return false;
    }
    uint16_t counts[16] = {0};
    for(unsigned i = 0; i < 256; ++i) {
        if(encoding->lengths[i]) {
            if(encoding->lengths[i] > 15) {
                return false;
            }
            ++counts[encoding->lengths[i]];
        }
    }
    for(unsigned bitLength = 0; bitLength < 16; ++bitLength) {
        if(!sink(context, counts[bitLength] >> 8) || !sink(context, counts[bitLength])) {
            return false;
        }
    }
    for(unsigned bitLength = 1; bitLength < 16; ++bitLength) {
        for(unsigned i = 0; i < 256; ++i) {
            if(encoding->lengths[i] == bitLength && !sink(context, i)) {
                return false;
            }
        }
    }
    unsigned used = 0, byte = 0;
    for(uint32_t i = 0; i < length; ++i) {
        uint8_t symbol = UsbFilesMemoryByte(source + i);
        unsigned width = encoding->lengths[symbol];
        if(!width || width > 15) {
            return false;
        }
        unsigned code = encoding->codes[symbol];
        while(width) {
            byte = (byte << 1) | ((code >> --width) & 1);
            if(++used == 8) {
                if(!sink(context, byte)) {
                    return false;
                }
                used = byte = 0;
            }
        }
    }
    return !used || sink(context, byte << (8 - used));
}

typedef struct {
    ArchiveEncoding* encoding;
    uint32_t bytes, crc;
} Counter;

static bool CountEncodedByte(void* context, uint8_t byte) {
    Counter* counter = context;
    if(counter->bytes < ARCHIVE_INLINE_BYTES) {
        counter->encoding->prefix[counter->bytes] = byte;
    }
    counter->crc = ArchiveCRCByte(counter->crc, byte);
    return ++counter->bytes <= 0x100000;
}

bool ArchiveCodecPrepare(uint32_t source, uint32_t length, ArchiveEncoding* encoding) {
    if(!encoding || length > 0x80000 || (length && (source < 0x400 || source > 0x80000 - length))) {
        return false;
    }
    encoding->codec = ARCHIVE_HUFFMAN;
    bool usable = BuildHuffmanCodes(source, length, encoding);
    uint32_t bits = 0, symbols = 0;
    if(usable) {
        for(unsigned i = 0; i < 256; ++i) {
            if(encoding->lengths[i]) {
                ++symbols;
            }
        }
        for(uint32_t i = 0; i < length; ++i) {
            bits += encoding->lengths[UsbFilesMemoryByte(source + i)];
        }
    }
    uint32_t stored = 32 + symbols + ((bits + 7) >> 3);
    if(!usable || ArchiveRecordSize(stored, 1) >= ArchiveRecordSize(length, 1)) {
        encoding->codec = ARCHIVE_RAW;
    }
    Counter count = {encoding, 0, 0xffffffff};
    if(!ArchiveCodecEmit(source, length, encoding, CountEncodedByte, &count)) {
        return false;
    }
    encoding->stored = count.bytes;
    encoding->storedChecksum = ~count.crc;
    return encoding->codec != ARCHIVE_RAW ||
           (encoding->stored == length && encoding->storedChecksum == encoding->checksum);
}

static bool ReadEncodedByte(ArchiveDecoder* decoder, uint32_t offset, uint8_t* value) {
    return ArchiveRecordBytes(decoder->record, offset, value, 1);
}

bool ArchiveDecodeBegin(ArchiveDecoder* decoder, const ArchiveRecord* record) {
    if(!decoder || !record || record->codec > ARCHIVE_HUFFMAN) {
        return false;
    }
    *decoder = (ArchiveDecoder){0};
    decoder->record = record;
    if(record->codec == ARCHIVE_RAW) {
        return record->stored == record->extent;
    }
    if(!record->extent || record->stored < 34) {
        return false;
    }
    uint32_t code = 0, total = 0;
    int32_t remaining = 1;
    uint8_t previous = 0;
    bool seen[256] = {0};
    for(unsigned bitLength = 0; bitLength < 16; ++bitLength) {
        uint8_t highByte, lowByte;
        if(!ReadEncodedByte(decoder, bitLength * 2, &highByte) ||
           !ReadEncodedByte(decoder, bitLength * 2 + 1, &lowByte)) {
            return false;
        }
        decoder->counts[bitLength] = (uint16_t)highByte << 8 | lowByte;
        if(!bitLength) {
            if(decoder->counts[bitLength]) {
                return false;
            }
            continue;
        }
        if(decoder->counts[bitLength] > 256 - total) {
            return false;
        }
        remaining = remaining * 2 - decoder->counts[bitLength];
        if(remaining < 0) {
            return false;
        }
        code = (code + decoder->counts[bitLength - 1]) << 1;
        decoder->first[bitLength] = code;
        decoder->start[bitLength] = total;
        total += decoder->counts[bitLength];
    }
    if(!total || (remaining && (total != 1 || decoder->counts[1] != 1)) ||
       32 + total >= record->stored) {
        return false;
    }
    for(unsigned bitLength = 1; bitLength < 16; ++bitLength) {
        for(unsigned i = 0; i < decoder->counts[bitLength]; ++i) {
            uint8_t symbol;
            if(!ReadEncodedByte(decoder, 32 + decoder->start[bitLength] + i, &symbol) ||
               seen[symbol] || (i && symbol <= previous)) {
                return false;
            }
            seen[symbol] = true;
            previous = symbol;
            decoder->symbols[decoder->start[bitLength] + i] = symbol;
            if(bitLength <= 8) {
                unsigned first = (decoder->first[bitLength] + i) << (8 - bitLength),
                         copies = 1u << (8 - bitLength);
                for(unsigned j = 0; j < copies; ++j) {
                    decoder->fast[first + j] = (bitLength << 8) | symbol;
                }
            }
        }
    }
    decoder->offset = 32 + total;
    /* Every code byte follows the >=33-byte dictionary, beyond the inline
     * callback gap. Cache its contiguous physical base after bounded parsing. */
    decoder->base = record->address + ARCHIVE_HEADER_BYTES - ArchiveRecordInline(record);
    return true;
}

bool ArchiveDecodeRead(ArchiveDecoder* decoder, void* output, uint32_t count) {
    if(!decoder || !decoder->record || !output || decoder->produced > decoder->record->extent ||
       count > decoder->record->extent - decoder->produced) {
        return false;
    }
    uint8_t* out = output;
    if(decoder->record->codec == ARCHIVE_RAW) {
        if(!ArchiveRecordBytes(decoder->record, decoder->produced, output, count)) {
            return false;
        }
        decoder->produced += count;
        decoder->offset = decoder->produced;
        return true;
    }
    for(uint32_t i = 0; i < count; ++i) {
        if(decoder->bits < 8 && decoder->offset < decoder->record->stored) {
            decoder->buffer = (uint16_t)(decoder->buffer << 8) |
                              UsbFilesMemoryByte(decoder->base + decoder->offset++);
            decoder->bits += 8;
        }
        if(decoder->bits >= 8) {
            uint16_t entry = decoder->fast[(decoder->buffer >> (decoder->bits - 8)) & 255];
            if(entry) {
                out[i] = entry;
                decoder->bits -= entry >> 8;
                ++decoder->produced;
                continue;
            }
        }
        unsigned code = 0;
        bool found = false;
        for(unsigned bitLength = 1; bitLength < 16; ++bitLength) {
            if(!decoder->bits) {
                if(decoder->offset >= decoder->record->stored) {
                    return false;
                }
                decoder->buffer = UsbFilesMemoryByte(decoder->base + decoder->offset++);
                decoder->bits = 8;
            }
            code = (code << 1) | ((decoder->buffer >> --decoder->bits) & 1);
            if(code >= decoder->first[bitLength] &&
               code - decoder->first[bitLength] < decoder->counts[bitLength]) {
                out[i] =
                    decoder->symbols[decoder->start[bitLength] + code - decoder->first[bitLength]];
                found = true;
                break;
            }
        }
        if(!found) {
            return false;
        }
        ++decoder->produced;
    }
    return decoder->produced != decoder->record->extent ||
           (decoder->offset == decoder->record->stored && decoder->bits < 8 &&
            !(decoder->buffer & ((1u << decoder->bits) - 1)));
}
