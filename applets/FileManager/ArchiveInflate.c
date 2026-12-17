/* RFC 1951. Decode canonical codes with per-block six-bit prefix tables.
 * Input addresses refer to immutable flash, separate from the output. */
#include "ArchiveCodec.h"
#include "UsbFiles.h"

static inline uint8_t byteAt(uint32_t address) {
#ifdef __m68k__
    return *(const uint8_t*)(uintptr_t)address;
#else
    return UsbFilesMemoryByte(address);
#endif
}

typedef struct {
    uint32_t p, end;
    uint32_t bits;
    unsigned left;
    bool failed, external, overflow;
    ArchiveProgress progress;
    void* context;
    uint32_t* crc; /* Non-null only for native verification without a file. */
} Input;

static unsigned take(Input* in, unsigned n) {
    while(in->left < n) {
        if(in->p == in->end) {
            in->failed = true;
            return 0;
        }
        in->bits |= (uint32_t)byteAt(in->p++) << in->left;
        in->left += 8;
    }
    unsigned v = in->bits & ((1u << n) - 1);
    in->bits >>= n;
    in->left -= n;
    return v;
}

typedef struct {
    uint16_t count[16];
    uint16_t* symbols;
} Tree;

/* Sort symbols by length, then symbol number. An empty distance
 * alphabet is usable only if no match is encountered. */
static bool build(Tree* t, const uint8_t* lens, unsigned n, bool codes) {
    uint16_t offsets[16];
    for(unsigned k = 0; k <= 15; k++)
        t->count[k] = 0;
    for(unsigned i = 0; i < n; i++)
        t->count[lens[i]]++;
    int32_t freeCodes = 1;
    unsigned start = 0;
    for(unsigned k = 1; k <= 15; k++) {
        freeCodes = 2 * freeCodes - t->count[k];
        if(freeCodes < 0) return false;
        offsets[k] = start;
        start += t->count[k];
    }
    if(freeCodes && (codes || start != t->count[1] || start > 1)) return false;
    for(unsigned i = 0; i < n; i++)
        if(lens[i]) t->symbols[offsets[lens[i]]++] = i;
    return true;
}

static unsigned symbol(Input* in, const Tree* t) {
    unsigned code = 0, first = 0;
    uint32_t bits = in->bits;
    unsigned left = in->left;
    for(unsigned k = 1; k <= 15; k++) {
        if(!left) {
            if(in->p == in->end) break;
            bits = byteAt(in->p++);
            left = 8;
        }
        code = 2 * code + (bits & 1);
        bits >>= 1;
        left--;
        unsigned count = t->count[k];
        if(code < count) {
            in->left = left;
            in->bits = bits;
            return t->symbols[first + code];
        }
        first += count;
        code -= count;
    }
    in->failed = true;
    return 0;
}

#define FAST_BITS 6
#define DIST_BITS 6

/* Tree construction is finished before lookup starts. Overlay the
 * temporary code lengths with both tables to limit peak stack. */
typedef union {
    uint8_t lens[320];
    struct {
        uint16_t literal[1u << FAST_BITS];
        uint16_t distance[1u << DIST_BITS];
    } fast;
} Scratch;

/* Low four bits hold the number of bits consumed. Zero requests the
 * canonical decoder. Increment codes in wire order, high bit first. */
static void prefixes(uint16_t* tab, unsigned width, const Tree* t) {
    unsigned size = 1u << width;
    for(unsigned i = 0; i < size; i++)
        tab[i] = 0;
    unsigned code = 0, index = 0;
    for(unsigned k = 1; k <= width; k++) {
        unsigned step = 1u << k;
        for(unsigned n = t->count[k]; n; n--) {
            uint16_t entry = (t->symbols[index++] << 4) | k;
            for(unsigned j = code; j < size; j += step)
                tab[j] = entry;
            unsigned bit = step >> 1;
            while(code & bit)
                bit >>= 1;
            code = (code & (bit - 1)) | bit;
        }
    }
}

static inline __attribute__((always_inline)) unsigned lookup(Input* in, const Tree* t,
                                                             const uint16_t* tab, unsigned width) {
    uint32_t bits = in->bits;
    unsigned left = in->left;
    while(left < width && in->p != in->end) {
        bits |= (uint32_t)byteAt(in->p++) << left;
        left += 8;
    }
    unsigned entry = tab[bits & ((1u << width) - 1)];
    unsigned n = entry & 15;
    if(!entry || n > left) {
        in->bits = bits;
        in->left = left;
        return symbol(in, t);
    }
    in->bits = bits >> n;
    in->left = left - n;
    return entry >> 4;
}

/* Return any complete prefetched bytes before a stored block or trailer. */
static inline void alignInput(Input* in) {
    in->p -= in->left / 8;
    in->bits = in->left = 0;
}

static bool trees(Input* in, unsigned kind, Tree* lit, Tree* dist, uint8_t* lens) {
    unsigned nl = 288, nd = 32;
    if(kind == 1) {
        for(unsigned i = 0; i < 288; i++)
            lens[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for(unsigned i = 288; i < 320; i++)
            lens[i] = 5;
    } else {
        static const uint8_t order[] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                        11, 4,  12, 3, 13, 2, 14, 1, 15};
        nl = 257 + take(in, 5);
        nd = 1 + take(in, 5);
        unsigned nc = 4 + take(in, 4);
        if(nl > 286) return false;
        for(unsigned i = 0; i < 19; i++)
            lens[order[i]] = i < nc ? take(in, 3) : 0;
        if(!build(lit, lens, 19, true)) return false;
        for(unsigned i = 0; i < nl + nd;) {
            unsigned s = symbol(in, lit), repeat = 1;
            if(in->failed) return false;
            if(s == 16) {
                if(!i) return false;
                repeat = 3 + take(in, 2);
                s = lens[i - 1];
            } else if(s >= 17) {
                repeat = s == 17 ? 3 + take(in, 3) : 11 + take(in, 7);
                s = 0;
            }
            if(repeat > nl + nd - i) return false;
            while(repeat--)
                lens[i++] = s;
        }
    }
    return !in->failed && lens[256] && build(lit, lens, nl, false) &&
           build(dist, lens + nl, nd, false);
}

/* Native records use a bounded window even when a destination is available. */
static inline __attribute__((always_inline)) void emitByte(Input* in, uint8_t* dst, uint32_t pos,
                                                           uint8_t value) {
    if(in->crc) {
        *in->crc = ArchiveCRCByte(*in->crc, value);
        dst[pos & (ARCHIVE_HISTORY - 1)] = value;
    } else {
        dst[pos] = value;
    }
}

static bool Fits(Input* in, uint32_t available, uint32_t length) {
    if(length <= available) return true;
    in->overflow = true;
    return false;
}

static bool inflateMember(Input* in, uint8_t* dst, uint32_t capacity, uint32_t* size) {
    uint16_t symbols[320];
    Scratch tmp;
    Tree lit, dist;
    lit.symbols = symbols;
    dist.symbols = symbols + 288;
    uint32_t used = 0;
    unsigned last;
    do {
        last = take(in, 1);
        unsigned kind = take(in, 2);
        if(in->failed || kind == 3) return false;
        if(!kind) {
            alignInput(in);
            unsigned n = take(in, 16);
            if(take(in, 16) != (n ^ 65535u) || in->failed || !Fits(in, capacity - used, n) ||
               n > (uint32_t)(in->end - in->p))
                return false;
            if(!dst) {
                used += n;
                in->p += n;
                continue;
            }
            while(n--)
                emitByte(in, dst, used++, byteAt(in->p++));
            continue;
        }
        if(!trees(in, kind, &lit, &dist, tmp.lens)) return false;
        prefixes(tmp.fast.literal, FAST_BITS, &lit);
        prefixes(tmp.fast.distance, DIST_BITS, &dist);
        uint32_t nextProgress = used + 1024;
        for(;;) {
            if(used >= nextProgress) {
                if(in->progress) in->progress(used, capacity, in->context);
                nextProgress = used + 1024;
            }
            unsigned s = lookup(in, &lit, tmp.fast.literal, FAST_BITS);
            if(in->failed || s > 285) return false;
            if(s == 256) break;
            if(s < 256) {
                if(!Fits(in, capacity - used, 1)) return false;
                if(dst) emitByte(in, dst, used, s);
                used++;
                continue;
            }
            unsigned length = s - 254;
            if(s == 285)
                length = 258;
            else if(s >= 265) {
                unsigned x = (s - 261) / 4;
                length = 3 + ((4 + ((s - 265) & 3)) << x) + take(in, x);
            }
            unsigned d = lookup(in, &dist, tmp.fast.distance, DIST_BITS);
            if(in->failed || d >= 30) return false;
            unsigned back = d + 1;
            if(d >= 4) {
                unsigned y = d / 2 - 1;
                back = 1 + ((2 + (d & 1)) << y) + take(in, y);
            }
            if(in->failed || back > used || !Fits(in, capacity - used, length)) return false;
            if(!in->external && back > ARCHIVE_HISTORY) return false;
            if(!dst) {
                used += length;
                continue;
            }
            /* Forward byte copies deliberately allow overlapping matches. */
            while(length--) {
                uint32_t pos = used - back;
                if(in->crc) pos &= ARCHIVE_HISTORY - 1;
                emitByte(in, dst, used, dst[pos]);
                used++;
            }
        }
    } while(!last);
    alignInput(in);
    *size = used;
    return true;
}

static bool DecodeNative(const ArchiveRecord* r, uint8_t* dst, uint32_t* crc,
                         ArchiveProgress progress, void* context) {
    uint32_t start = r->address + ARCHIVE_HEADER_BYTES;
    Input in = {
        .p = start, .end = start + r->stored, .crc = crc, .progress = progress, .context = context};
    uint32_t n;
    return inflateMember(&in, dst, r->extent, &n) && n == r->extent && in.p == in.end;
}

bool ArchiveVerifyDeflate(const ArchiveRecord* r) {
    uint8_t history[ARCHIVE_HISTORY];
    uint32_t crc = ~0u;
    return DecodeNative(r, history, &crc, 0, 0) && ~crc == r->checksum;
}

bool ArchiveDecode(const ArchiveRecord* r, uint8_t* dst, ArchiveProgress progress, void* context) {
    if(!r || (!dst && r->extent)) return false;
    if(r->codec == ARCHIVE_RAW) {
        if(r->stored != r->extent) return false;
        for(uint32_t i = 0; i < r->extent; i++) {
            dst[i] = byteAt(r->address + ARCHIVE_HEADER_BYTES + i);
            if(progress && (i & 1023) == 1023) progress(i + 1, r->extent, context);
        }
    } else if(r->codec != ARCHIVE_DEFLATE || !DecodeNative(r, dst, 0, progress, context))
        return false;
    if(progress) progress(r->extent, r->extent, context);
    return true;
}

/* The 68000 faults on odd word loads. Keep wire fields bytewise. */
static uint8_t wireByte(uint32_t p) {
#ifdef __m68k__
    return *(const volatile uint8_t*)(uintptr_t)p;
#else
    return byteAt(p);
#endif
}
static unsigned le16(uint32_t p) {
    return wireByte(p + 0) + 256u * wireByte(p + 1);
}
static uint32_t le32(uint32_t p) {
    return wireByte(p + 0) | ((uint32_t)wireByte(p + 1) << 8) | ((uint32_t)wireByte(p + 2) << 16) |
           ((uint32_t)wireByte(p + 3) << 24);
}

bool ArchiveGzipDecode(uint32_t src, uint32_t bytes, uint8_t* dst, uint32_t capacity,
                       uint32_t* written) {
    uint32_t end = src + bytes;
    uint32_t total = 0;
    *written = 0;
    do {
        uint32_t header = src;
        if(end - src < 18 || wireByte(src + 0) != 31 || wireByte(src + 1) != 139 ||
           wireByte(src + 2) != 8 || (wireByte(src + 3) & 224))
            return false;
        unsigned flags = wireByte(src + 3);
        src += 10;
        if(flags & 4) {
            if(end - src < 2) return false;
            unsigned n = le16(src);
            src += 2;
            if(n > (uint32_t)(end - src)) return false;
            src += n;
        }
        for(unsigned mask = 8; mask <= 16; mask *= 2) {
            if(flags & mask) {
                while(src < end && byteAt(src))
                    src++;
                if(src == end) return false;
                src++;
            }
        }
        if(flags & 2) {
            if(end - src < 2 || (ArchiveMemoryCRC(header, src - header) & 65535u) != le16(src))
                return false;
            src += 2;
        }
        Input in = {.p = src, .end = end, .external = true};
        uint32_t n;
        if(!inflateMember(&in, dst ? dst + total : 0, capacity - total, &n)) {
            if(in.overflow) *written = UINT32_MAX;
            return false;
        }
        src = in.p;
        if(end - src < 8 || le32(src + 4) != n || (dst && le32(src) != ArchiveCRC(dst + total, n)))
            return false;
        src += 8;
        total += n;
    } while(src < end);
    *written = total;
    return true;
}
