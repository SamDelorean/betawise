/* Read-only Dwn4 loader. Big-endian 68000, stable flash, trusted input.
 * Only the verified RAM worker may issue flash commands. */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Fixture selection only. A real installer must check detected bounds,
 * flash geometry, RAM and firmware identity before installing a shim. */
#ifdef DWN4_AUTO
#if defined(NEO) == defined(AS)
#error Select a hardware family
#endif
#ifdef NEO
enum { RAM_TOP = 0x80000, COMMITTED = 0, FAMILY_LIMIT = 0x800000 };
#else
enum { RAM_TOP = 0x40000, COMMITTED = 255, FAMILY_LIMIT = 0x500000 };
#endif
typedef struct { uint32_t first, end, checksum; } Bounds;
extern const Bounds InstalledBounds;
#else
#if defined(DWN4_NEO_315_4M) == defined(DWN4_AS3000_301_1M)
#error Select exactly one qualified fixture
#endif
#if defined(DWN4_NEO_315_4M) && defined(NEO) && !defined(AS)
enum { FLASH_BASE = 0x470000, FLASH_BYTES = 0x390000, RAM_TOP = 0x80000, COMMITTED = 0 };
#elif defined(DWN4_AS3000_301_1M) && defined(AS) && !defined(NEO)
enum { FLASH_BASE = 0x408000, FLASH_BYTES = 0xb8000, RAM_TOP = 0x40000, COMMITTED = 255 };
#else
#error Select an audited platform
#endif
#endif
enum { STRIDE = 128, RAM_BYTES = 8192, STACK_BYTES = 1024 };
enum { FAILED = -1, IDLE = 0, READY = 1 };

typedef struct {
    uint32_t source[3], checksum;
    uint16_t length;
} Part;

typedef struct {
    uint32_t tag, oldAddress, destination, packedLength, imageCRC;
    Part part[2];
    uint32_t site[4];
    uint16_t flags;
    uint32_t checksum;
    uint16_t commit;
} Record;

enum { BODY_BYTES = offsetof(Record, checksum) };
_Static_assert(sizeof(Part) == 18 && sizeof(Record) == 80 && BODY_BYTES == 74,
               "Dwn4 requires 68000 word alignment");
_Static_assert(sizeof(Record) <= STRIDE,
               "Last scan position must contain a complete record");

static uint32_t crc32_ieee(const uint8_t *data, uint16_t length)
{
    uint32_t crc = 0xffffffffu;
    while (length--) {
        crc ^= *data++;
        for (uint16_t bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
    }
    return crc ^ 0xffffffffu;
}

#ifdef DWN4_AUTO
/* The upper limit is a sanity check, not a probe. The installer already
 * intersected native bounds with physical capacity. No dependency on SRAM. */
static bool valid_bounds(const Bounds *bounds)
{
    return crc32_ieee((const uint8_t *)bounds, 8) == bounds->checksum &&
           bounds->first >= 0x408000 && bounds->first < bounds->end &&
           bounds->end <= FAMILY_LIMIT && !((bounds->first | bounds->end) % STRIDE);
}
#endif

static bool published(const Record *record, uint32_t offset)
{
    if (record->tag != 0x44776e34u || record->commit != COMMITTED)
        return false;
    if (crc32_ieee((const uint8_t *)record, BODY_BYTES) != record->checksum)
        return false;
    for (unsigned i = 0; i < 4; ++i)
        if (record->site[i] == offset)
            return true;
    return false;
}

static bool same_body(const Record *a, const Record *b)
{
    const uint8_t *left = (const uint8_t *)a, *right = (const uint8_t *)b;
    for (unsigned i = 0; i < BODY_BYTES; ++i)
        if (left[i] != right[i])
            return false;
    return true;
}

/* Caller has checked that length is nonzero and fits remaining RAM. */
static bool load_part(const Part *part, const uint8_t *flash, uint32_t span, uint8_t *ram)
{
    uint32_t length = part->length;
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t offset = part->source[i];
        if (length > span || offset > span - length)
            return false;
        for (uint32_t j = 0; j < length; ++j)
            ram[j] = flash[offset + j];
        if (crc32_ieee(ram, length) == part->checksum)
            return true;
    }
    return false;
}

static int load_worker(const uint8_t *flash, uint32_t span, uint8_t *ram, const Record **chosen)
{
    const Record *found = NULL;
    for (uint32_t offset = 0; offset < span; offset += STRIDE) {
        const Record *record = (const Record *)(flash + offset);
        if (!published(record, offset))
            continue;
        if (found && !same_body(found, record))
            return FAILED;
        found = record;
    }
    if (!found)
        return IDLE;

    uint32_t remaining = RAM_BYTES - STACK_BYTES;
    for (unsigned i = 0; i < 2; ++i) {
        const Part *part = &found->part[i];
        uint32_t length = part->length;
        if (!length) {
            if (i == 0)
                return FAILED;
            break;
        }
        if ((length & 1) || length > remaining)
            return FAILED;
        if (!load_part(part, flash, span, ram))
            return FAILED;
        remaining -= length;
        ram += length;
    }
    *chosen = found;
    return READY;
}

#ifdef HOST_TEST
int grid(const uint8_t *flash, uint8_t *ram, const void **out)
{
    const Record *record = NULL;
#ifdef DWN4_AUTO
    if (!valid_bounds(&InstalledBounds))
        return FAILED;
    int status = load_worker(flash, InstalledBounds.end - InstalledBounds.first, ram, &record);
#else
    int status = load_worker(flash, FLASH_BYTES, ram, &record);
#endif
    *out = record;
    return status;
}
uint32_t check_crc(const uint8_t *data, uint32_t length)
{
    return crc32_ieee(data, length);
}
#else
#ifdef DWN4_AUTO
typedef int (*Worker)(const Record *, const Bounds *);
#else
typedef int (*Worker)(const Record *);
#endif
int RecoveryBootstrapCheck(void)
{
    const Record *record = NULL;
    uint8_t *ram = (uint8_t *)(RAM_TOP - RAM_BYTES);
#ifdef DWN4_AUTO
    if (!valid_bounds(&InstalledBounds))
        return FAILED;
    uint32_t first = InstalledBounds.first;
    int status = load_worker((const uint8_t *)first, InstalledBounds.end - first, ram, &record);
#else
    int status = load_worker((const uint8_t *)FLASH_BASE, FLASH_BYTES, ram, &record);
#endif
    if (status != READY)
        return status;
#ifdef DWN4_AUTO
    return ((Worker)ram)(record, &InstalledBounds);
#else
    return ((Worker)ram)(record);
#endif
}
#endif
