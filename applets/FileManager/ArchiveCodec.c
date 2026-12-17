/* Bounded RFC 1951 encoder. A fixed,
 * complete code-length alphabet describes the per-file literal tree.
 * Widths 1..15 have codes 0000..1110. Zero and repeat-zero (18) use
 * 11110 and 11111. The two repeat-previous/short-zero symbols are unused. */
#include "ArchiveCodec.h"
#include "UsbFiles.h"

static inline uint8_t readByte(uint32_t a) {
#ifdef __m68k__
    return *(volatile const uint8_t*)(uintptr_t)a;
#else
    return UsbFilesMemoryByte(a);
#endif
}

static const uint8_t rev[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
static inline unsigned flip(uint8_t b) {
    return (rev[b & 15] << 4) | rev[b >> 4];
}
static unsigned reverse(unsigned v, unsigned n) {
    return flip(v) >> (8 - n);
}
typedef struct {
    ArchiveSink sink;
    void* ctx;
    uint32_t buf;
    unsigned bits;
} Bits;

/* Assemble codes most significant bit first and reverse each output byte.
 * Numeric extra fields are reversed individually before this step. */
static inline bool put(Bits* b, unsigned value, unsigned width) {
    b->buf = (b->buf << width) | value;
    b->bits += width;
    while(b->bits >= 8) {
        b->bits -= 8;
        if(!b->sink(b->ctx, flip(b->buf >> b->bits))) return false;
    }
    return true;
}

static bool header(Bits* b, const ArchiveEncoding* e) {
    if(!put(b, 5, 3) || !put(b, reverse(NSYM - 257, 5), 5) || !put(b, reverse(NDIST - 1, 5), 5) ||
       !put(b, 15, 4))
        return false;
    /* RFC order 16,17,18,0,8,7,... */
    for(unsigned i = 0; i < 19; i++)
        if(!put(b, i < 2 ? 0 : i < 4 ? 5 : 1, 3)) return false;
    for(unsigned i = 0; i < NSYM;) {
        unsigned w = e->lengths[i++];
        if(w) {
            if(!put(b, w - 1, 4)) return false;
        } else {
            unsigned n = 1;
            while(n < 138 && i < NSYM && !e->lengths[i]) {
                n++;
                i++;
            }
            if(n >= 11) {
                if(!put(b, 31, 5) || !put(b, reverse(n - 11, 7), 7)) return false;
            } else
                while(n--)
                    if(!put(b, 30, 5)) return false;
        }
    }
    /* 12 four-bit and 8 five-bit codes. */
    for(unsigned i = 0; i < NDIST; i++)
        if(!put(b, i < 12 ? 3 : 4, 4)) return false;
    return true;
}

/* Single-candidate 1 KiB history. Recheck all bytes after a 16-bit index
 * wrap. A stale entry may miss a match but cannot create a false one. */
static inline __attribute__((always_inline)) unsigned hash(uint32_t a) {
    unsigned x = readByte(a);
    x = (x * 33) ^ readByte(a + 1);
    x = (x * 33) ^ readByte(a + 2);
    return (x ^ (x >> 9)) & 511;
}
static unsigned extraLength(unsigned sym) {
    return sym < 265 || sym == 285 ? 0 : (sym - 261) / 4;
}
static unsigned baseLength(unsigned sym, unsigned x) {
    return sym == 285 ? 258 : !x ? sym - 254 : 3 + ((4 + ((sym - 265) & 3)) << x);
}
static unsigned extraDistance(unsigned d) {
    return d < 4 ? 0 : d / 2 - 1;
}
static unsigned baseDistance(unsigned d, unsigned x) {
    return !x ? d + 1 : 1 + ((2 + (d & 1)) << x);
}

/* Run the identical matcher for the frequency, counting and output passes. */
static __attribute__((noinline)) bool
EncodeTokens(uint32_t src, uint32_t n, const ArchiveEncoding* e, uint32_t* freq, Bits* b) {
    uint16_t heads[512] = {0};
    for(uint32_t i = 0;;) {
        unsigned sym = i < n ? readByte(src + i) : 256, advance = 1;
        unsigned distance = 0;
        if(i + 2 < n) {
            unsigned bucket = hash(src + i);
            distance = (uint16_t)(i - heads[bucket]);
            heads[bucket] = i;
            unsigned len = 0;
            if(distance && distance <= ARCHIVE_HISTORY && distance <= i) {
                while(len < 258 && i + len < n &&
                      readByte(src + i + len) == readByte(src + i + len - distance))
                    len++;
            }
            if(len >= 3) {
                advance = len;
                sym = len == 258 ? 285 : 257;
                while(sym < 284 && baseLength(sym + 1, extraLength(sym + 1)) <= len)
                    sym++;
            }
            for(unsigned j = 1; j < advance && i + j + 2 < n; j++)
                heads[hash(src + i + j)] = i + j;
        }
        if(freq)
            ++freq[sym];
        else {
            if(!e->lengths[sym] || !put(b, e->codes[sym], e->lengths[sym])) return false;
            if(distance && advance >= 3) {
                unsigned x = extraLength(sym), d = 0;
                if(!put(b, reverse(advance - baseLength(sym, x), x), x)) return false;
                while(d < 19 && baseDistance(d + 1, extraDistance(d + 1)) <= distance)
                    d++;
                x = extraDistance(d);
                if(!put(b, d < 12 ? d : 24 + d - 12, d < 12 ? 4 : 5) ||
                   !put(b, reverse(distance - baseDistance(d, x), x), x))
                    return false;
            }
        }
        if(sym == 256) return true;
        i += advance;
    }
}

static __attribute__((noinline)) bool BuildHuffmanCodes(uint32_t src, uint32_t n,
                                                        ArchiveEncoding* e) {
    /* Once consumed, a weight becomes a tagged parent index. */
    enum { LIMIT = NSYM * 2 - 1 };
    const uint32_t tag = 0x80000000u;
    uint32_t nodes[LIMIT] = {0};
    if(!EncodeTokens(src, n, e, nodes, 0)) return false;
    unsigned end = NSYM;
    while(end < LIMIT) {
        unsigned a = LIMIT, b = LIMIT;
        for(unsigned i = 0; i < end; i++) {
            if(!nodes[i] || nodes[i] >= tag) continue;
            if(a == LIMIT || nodes[i] < nodes[a]) {
                b = a;
                a = i;
            } else if(b == LIMIT || nodes[i] < nodes[b])
                b = i;
        }
        if(b == LIMIT) break;
        nodes[end] = nodes[a] + nodes[b];
        nodes[a] = nodes[b] = tag | end++;
    }
    uint16_t counts[16] = {0}, next[16] = {0};
    for(unsigned i = 0; i < NSYM; i++) {
        unsigned w = 0;
        for(unsigned j = i; nodes[j] >= tag; j = nodes[j] & ~tag)
            if(++w > 15) return false;
        e->lengths[i] = w;
        if(w) counts[w]++;
    }
    for(unsigned w = 1; w <= 15; w++)
        next[w] = (next[w - 1] + counts[w - 1]) << 1;
    for(unsigned i = 0; i < NSYM; i++)
        if(e->lengths[i]) e->codes[i] = next[e->lengths[i]]++;
    return true;
}

bool ArchiveCodecEmit(uint32_t src, uint32_t n, const ArchiveEncoding* e, ArchiveSink sink,
                      void* ctx) {
    if(!e || !sink || n > 0x80000 || (n && (src < 0x400 || src > 0x80000 - n))) return false;
    if(e->codec == ARCHIVE_RAW) {
        for(uint32_t i = 0; i < n; i++)
            if(!sink(ctx, readByte(src + i))) return false;
        return true;
    }
    if(e->codec != ARCHIVE_DEFLATE) return false;
    Bits b = {sink, ctx, 0, 0};
    return header(&b, e) && EncodeTokens(src, n, e, 0, &b) && put(&b, 0, (8 - b.bits) & 7);
}
static bool count(void* ctx, uint8_t v) {
    ArchiveEncoding* e = ctx;
    e->storedChecksum = ArchiveCRCByte(e->storedChecksum, v);
    e->stored++;
    return true;
}
bool ArchiveCodecPrepare(uint32_t src, uint32_t n, ArchiveEncoding* e) {
    if(!e || n > 0x80000 || (n && (src < 0x400 || src > 0x80000 - n))) return false;
    e->checksum = ArchiveMemoryCRC(src, n);
    if(n > 16 && BuildHuffmanCodes(src, n, e)) {
        e->codec = ARCHIVE_DEFLATE;
        e->stored = 0;
        e->storedChecksum = ~0u;
        if(!ArchiveCodecEmit(src, n, e, count, e)) return false;
        e->storedChecksum = ~e->storedChecksum;
        if(e->stored <= 0x80000 && ArchiveRecordSize(e->stored) < ArchiveRecordSize(n)) return true;
    }
    e->codec = ARCHIVE_RAW;
    e->stored = n;
    e->storedChecksum = e->checksum;
    return true;
}
