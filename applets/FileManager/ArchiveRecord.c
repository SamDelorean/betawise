#include "ArchiveRecord.h"
#include "ArchiveCodec.h"
#include "UsbFiles.h"

/* Header offsets shared by encoding, validation and CRC coverage.
 * Keep the native callback word out of the inline payload. */
enum {
    FORMAT_MAGIC_OFFSET = 0x18,
    VERSION_OFFSET = 0x1c,
    CODEC_OFFSET = 0x1d,
    LAYOUT_OFFSET = 0x1e,
    STATE_OFFSET = 0x1f,
    OWNER_OFFSET = 0x20,
    GROUP_OFFSET = 0x22,
    FLAGS_OFFSET = 0x23,
    EXTENT_OFFSET = 0x24,
    STORED_SIZE_OFFSET = 0x28,
    DECODED_CRC_OFFSET = 0x2c,
    HEADER_CRC_OFFSET = 0x30,
    SERIAL_OFFSET = 0x34,
    STORED_CRC_OFFSET = 0x38,
    LENGTH_OFFSET = 0x3c,
    SAVED_OFFSET = 0x40,
    CAPACITY_OFFSET = 0x44,
    RESERVED_OFFSET = 0x48,
    POSITION_OFFSET = 0x4c,
    PASSWORD_OFFSET = 0x50,
    OPAQUE_OFFSET = 0x57,
    NATIVE_FLAGS_OFFSET = 0x58,
    NAME_OFFSET = 0x5c,
    FILE_ID_OFFSET = 0x6c,
    TAG_OFFSET = 0x6e,
    INLINE_OFFSET = 0x70,
    CALLBACK_OFFSET = 0x84
};

static uint16_t Read16(const uint8_t* p) {
    return (uint16_t)p[0] << 8 | p[1];
}

static uint32_t Read32(const uint8_t* p) {
    return (uint32_t)Read16(p) << 16 | Read16(p + 2);
}

static void Put16(uint8_t* p, uint16_t value) {
    p[0] = value >> 8;
    p[1] = value;
}

static void Put32(uint8_t* p, uint32_t value) {
    Put16(p, value >> 16);
    Put16(p + 2, value);
}

uint32_t ArchiveCRCByte(uint32_t crc, uint8_t byte) {
    static const uint32_t table[16] = {0,          0x1db71064, 0x3b6e20c8, 0x26d930ac,
                                       0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
                                       0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
                                       0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    crc ^= byte;
    crc = (crc >> 4) ^ table[crc & 15];
    return (crc >> 4) ^ table[crc & 15];
}

uint32_t ArchiveCRC(const void* data, uint32_t bytes) {
    const uint8_t* p = data;
    uint32_t crc = 0xffffffff;
    while(bytes--) {
        crc = ArchiveCRCByte(crc, *p++);
    }
    return ~crc;
}

uint32_t ArchiveMemoryCRC(uint32_t address, uint32_t bytes) {
    uint32_t crc = 0xffffffff;
    while(bytes--) {
        crc = ArchiveCRCByte(crc, UsbFilesMemoryByte(address++));
    }
    return ~crc;
}

static uint32_t HeaderCRC(const uint8_t* header) {
    uint32_t crc = 0xffffffff;
    for(unsigned i = 0; i < ARCHIVE_HEADER_BYTES; ++i) {
        if(i != STATE_OFFSET && (i < HEADER_CRC_OFFSET || i >= SERIAL_OFFSET)) {
            crc = ArchiveCRCByte(crc, header[i]);
        }
    }
    return ~crc;
}

uint32_t ArchiveRecordSize(uint32_t stored, uint8_t layout) {
    if(layout > 1 || stored > 0x80000) {
        return 0;
    }
    if(layout) {
        stored = stored > ARCHIVE_INLINE_BYTES ? stored - ARCHIVE_INLINE_BYTES : 0;
    }
    return (ARCHIVE_HEADER_BYTES + stored + 5) & ~1u;
}

uint32_t ArchiveRecordInline(const ArchiveRecord* record) {
    return record && record->layout == 1
               ? (record->stored < ARCHIVE_INLINE_BYTES ? record->stored : ARCHIVE_INLINE_BYTES)
               : 0;
}

uint32_t ArchiveRecordSpan(const ArchiveRecord* record, uint32_t offset, uint32_t* bytes) {
    if(bytes) {
        *bytes = 0;
    }
    if(!record || !bytes || record->layout > 1 || offset >= record->stored) {
        return 0;
    }
    uint32_t prefix = ArchiveRecordInline(record);
    if(offset < prefix) {
        *bytes = prefix - offset;
        return record->address + 0x70 + offset;
    }
    *bytes = record->stored - offset;
    return record->address + ARCHIVE_HEADER_BYTES + offset - prefix;
}

static bool HasValidNativeMetadata(const ArchiveRecord* record) {
    const ArchiveNative* native = &record->native;
    if(!native->id || native->id == 0xcb || (native->id >> 8) != record->group ||
       native->capacity > 0x80000 || native->length > record->extent ||
       native->saved > record->extent || record->extent > native->capacity ||
       native->reserved > native->capacity || native->position > native->capacity ||
       record->extent != (native->length > native->saved ? native->length : native->saved)) {
        return false;
    }
    bool name = false, password = false;
    for(unsigned i = 0; i < 16; ++i) {
        if(!native->name[i]) {
            name = true;
        }
    }
    for(unsigned i = 0; i < 7; ++i) {
        if(!native->password[i]) {
            password = true;
        }
    }
    return name && password;
}

static bool IsValidRecord(const ArchiveRecord* record) {
    return record && record->serial && record->address >= 0x400000 && !(record->address & 1) &&
           record->address <= 0x800000 && record->size <= 0x800000 - record->address &&
           record->layout <= 1 && record->codec <= ARCHIVE_HUFFMAN &&
           (record->codec != ARCHIVE_RAW ||
            (record->stored == record->extent && record->checksum == record->storedChecksum)) &&
           (record->codec != ARCHIVE_HUFFMAN ||
            (record->extent && record->stored >= 34 &&
             ArchiveRecordSize(record->stored, record->layout) <
                 ArchiveRecordSize(record->extent, record->layout))) &&
           (record->state == ARCHIVE_LIVE || record->state == ARCHIVE_DELETED) &&
           record->stored <= 0x80000 &&
           record->size == ArchiveRecordSize(record->stored, record->layout) &&
           HasValidNativeMetadata(record);
}

bool ArchiveRecordBuild(uint8_t header[ARCHIVE_HEADER_BYTES], const ArchiveRecord* record,
                        const void* inlineBytes) {
    uint32_t prefix = ArchiveRecordInline(record);
    if(!header || !IsValidRecord(record) || (prefix && !inlineBytes)) {
        return false;
    }
    for(unsigned i = 0; i < ARCHIVE_HEADER_BYTES; ++i) {
        header[i] = 255;
    }
    Put32(header, 0xc0ffeead);
    Put32(header + 4, record->size);
    Put32(header + 8, 0);
    Put32(header + 12, 0);
    Put32(header + 16, 0xfe000000);
    Put16(header + 20, ARCHIVE_FILE_KIND);
    Put16(header + 22, 0);
    Put32(header + FORMAT_MAGIC_OFFSET, ARCHIVE_RECORD_MAGIC);
    header[VERSION_OFFSET] = 0;
    header[CODEC_OFFSET] = record->codec;
    header[LAYOUT_OFFSET] = record->layout;
    header[STATE_OFFSET] = record->state;
    Put16(header + OWNER_OFFSET, record->owner);
    header[GROUP_OFFSET] = record->group;
    header[FLAGS_OFFSET] = 0;
    Put32(header + EXTENT_OFFSET, record->extent);
    Put32(header + STORED_SIZE_OFFSET, record->stored);
    Put32(header + DECODED_CRC_OFFSET, record->checksum);
    Put32(header + SERIAL_OFFSET, record->serial);
    Put32(header + STORED_CRC_OFFSET, record->storedChecksum);
    const ArchiveNative* native = &record->native;
    Put32(header + LENGTH_OFFSET, native->length);
    Put32(header + SAVED_OFFSET, native->saved);
    Put32(header + CAPACITY_OFFSET, native->capacity);
    Put32(header + RESERVED_OFFSET, native->reserved);
    Put32(header + POSITION_OFFSET, native->position);
    for(unsigned i = 0; i < 7; ++i) {
        header[PASSWORD_OFFSET + i] = native->password[i];
    }
    header[OPAQUE_OFFSET] = native->opaque;
    Put32(header + NATIVE_FLAGS_OFFSET, native->flags);
    for(unsigned i = 0; i < 16; ++i) {
        header[NAME_OFFSET + i] = native->name[i];
    }
    Put16(header + FILE_ID_OFFSET, native->id);
    Put16(header + TAG_OFFSET, native->tag);
    for(unsigned i = 0; i < prefix; ++i) {
        header[INLINE_OFFSET + i] = ((const uint8_t*)inlineBytes)[i];
    }
    Put32(header + CALLBACK_OFFSET, 0x88);
    Put32(header + HEADER_CRC_OFFSET, HeaderCRC(header));
    return true;
}

static int32_t ReadRecord(uint32_t address, uint32_t end, ArchiveRecord* record, bool pending) {
    if(!record || (address & 1) || address < 0x400000 || end > 0x800000 || address > end ||
       end - address < 140) {
        return ARCHIVE_RECORD_INVALID;
    }
    uint8_t header[ARCHIVE_HEADER_BYTES] __attribute__((aligned(2)));
    for(unsigned i = 0; i < sizeof header; ++i) {
        header[i] = UsbFilesMemoryByte(address + i);
    }
    if(pending) {
        uint32_t magic = Read32(header);
        if(magic == 0xc0ffeead || (magic & 0xc0ffeead) != 0xc0ffeead) {
            return ARCHIVE_RECORD_OTHER;
        }
        Put32(header, 0xc0ffeead);
    }
    if(Read32(header) != 0xc0ffeead || Read16(header + 20) != ARCHIVE_FILE_KIND ||
       Read32(header + FORMAT_MAGIC_OFFSET) != ARCHIVE_RECORD_MAGIC) {
        return ARCHIVE_RECORD_OTHER;
    }
    if(header[VERSION_OFFSET] || header[CODEC_OFFSET] > ARCHIVE_HUFFMAN ||
       header[LAYOUT_OFFSET] > 1 || header[FLAGS_OFFSET]) {
        return ARCHIVE_RECORD_UNSUPPORTED;
    }
    if(Read32(header + 8) || Read32(header + 12) || Read32(header + 16) != 0xfe000000 ||
       Read16(header + 22) || Read32(header + CALLBACK_OFFSET) != 0x88 ||
       HeaderCRC(header) != Read32(header + HEADER_CRC_OFFSET)) {
        return ARCHIVE_RECORD_INVALID;
    }
    record->address = address;
    record->size = Read32(header + 4);
    record->owner = Read16(header + OWNER_OFFSET);
    record->group = header[GROUP_OFFSET];
    record->codec = header[CODEC_OFFSET];
    record->layout = header[LAYOUT_OFFSET];
    record->state = header[STATE_OFFSET];
    record->extent = Read32(header + EXTENT_OFFSET);
    record->stored = Read32(header + STORED_SIZE_OFFSET);
    record->checksum = Read32(header + DECODED_CRC_OFFSET);
    record->serial = Read32(header + SERIAL_OFFSET);
    record->storedChecksum = Read32(header + STORED_CRC_OFFSET);
    ArchiveNative* native = &record->native;
    native->length = Read32(header + LENGTH_OFFSET);
    native->saved = Read32(header + SAVED_OFFSET);
    native->capacity = Read32(header + CAPACITY_OFFSET);
    native->reserved = Read32(header + RESERVED_OFFSET);
    native->position = Read32(header + POSITION_OFFSET);
    for(unsigned i = 0; i < 7; ++i) {
        native->password[i] = header[PASSWORD_OFFSET + i];
    }
    native->opaque = header[OPAQUE_OFFSET];
    native->flags = Read32(header + NATIVE_FLAGS_OFFSET);
    for(unsigned i = 0; i < 16; ++i) {
        native->name[i] = header[NAME_OFFSET + i];
    }
    native->id = Read16(header + FILE_ID_OFFSET);
    native->tag = Read16(header + TAG_OFFSET);
    if(!IsValidRecord(record) || record->size > end - address) {
        return ARCHIVE_RECORD_INVALID;
    }
    if(pending) {
        return ARCHIVE_RECORD_OK;
    }
    uint32_t footer = address + record->size - 4;
    if(UsbFilesMemoryByte(footer) != 0xca || UsbFilesMemoryByte(footer + 1) != 0xfe ||
       UsbFilesMemoryByte(footer + 2) != 0xfe || UsbFilesMemoryByte(footer + 3) != 0xed) {
        return ARCHIVE_RECORD_INVALID;
    }
    return ARCHIVE_RECORD_OK;
}

int32_t ArchiveRecordRead(uint32_t address, uint32_t end, ArchiveRecord* record) {
    return ReadRecord(address, end, record, false);
}

int32_t ArchiveRecordPending(uint32_t address, uint32_t end, ArchiveRecord* record) {
    return ReadRecord(address, end, record, true);
}

bool ArchiveRecordBytes(const ArchiveRecord* record, uint32_t offset, void* output,
                        uint32_t count) {
    if(!record || !output || offset > record->stored || count > record->stored - offset) {
        return false;
    }
    uint8_t* bytes = output;
    while(count) {
        uint32_t span, address = ArchiveRecordSpan(record, offset, &span);
        if(!address || !span) {
            return false;
        }
        if(span > count) {
            span = count;
        }
        count -= span;
        offset += span;
        while(span--) {
            *bytes++ = UsbFilesMemoryByte(address++);
        }
    }
    return true;
}

bool ArchiveRecordVerify(const ArchiveRecord* record) {
    if(!record || !IsValidRecord(record)) {
        return false;
    }
    uint32_t crc = 0xffffffff, offset = 0;
    while(offset < record->stored) {
        uint32_t span, address = ArchiveRecordSpan(record, offset, &span);
        if(!address || !span) {
            return false;
        }
        offset += span;
        while(span--) {
            crc = ArchiveCRCByte(crc, UsbFilesMemoryByte(address++));
        }
    }
    if(~crc != record->storedChecksum) {
        return false;
    }
    if(record->codec == ARCHIVE_RAW) {
        return record->checksum == record->storedChecksum;
    }
    ArchiveDecoder decoder;
    if(!ArchiveDecodeBegin(&decoder, record)) {
        return false;
    }
    uint8_t bytes[256];
    crc = 0xffffffff;
    for(uint32_t offset = 0; offset < record->extent;) {
        uint32_t count = record->extent - offset;
        if(count > sizeof bytes) {
            count = sizeof bytes;
        }
        if(!ArchiveDecodeRead(&decoder, bytes, count)) {
            return false;
        }
        for(unsigned i = 0; i < count; ++i) {
            crc = ArchiveCRCByte(crc, bytes[i]);
        }
        offset += count;
    }
    return ~crc == record->checksum;
}
