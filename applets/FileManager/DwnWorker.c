/* Runs entirely from reserved RAM. Offsets are relative to the first
 * applet. No pointers into File Manager survive an erase. */
#include "Platform.h"
#include "RecoveryDisplay.h"
#include "Dwn4.h"
#include "FlashEngine.h"
#include "downward-search.c"
#define B(a) (*(volatile U*)(uintptr_t)(a))
#define H(a) (*(volatile W*)(uintptr_t)(a))
#define L(a) (*(volatile D*)(uintptr_t)(a))
extern int32_t FlashWorker(FlashCommand*);

typedef struct {
    Search s;
    DwnRecord r;
    const DwnConfig* c;
    U buf[256];
} Work;

_Static_assert(sizeof(Work) + sizeof(DwnRecord) <= 2048, "reserved workspace");

static int writeFlash(Work* w, D offset, const void* data, D len) {
    const DwnConfig* c = w->c;
    FlashCommand cmd;
    cmd.operation = data ? 1 : 2;
    cmd.base = 0x400000;
    cmd.address = c->begin + offset;
    cmd.source = (uintptr_t)data;
    cmd.length = len;
    cmd.polls = 16000000;
    cmd.family = c->family;
    cmd.width = c->width;
    cmd.commandMask = c->mask;
    cmd.unlock1 = c->unlock1;
    cmd.unlock2 = c->unlock2;
    return FlashWorker(&cmd);
}

static int erase(Work* w, D a, D len) {
    /* An interrupted erase can read entirely FF. Once a sector has
     * been proved expendable, complete a real erase before reusing it.
     * Replay the bounded obsolete range too, without an erase journal. */
    return writeFlash(w, a, 0, len);
}

static int same(Work* w, D x) {
    for(D i = 0; i < 80; i++) {
        if(w->s.f[x + i] != ((U*)&w->r)[i]) {
            return 0;
        }
    }
    return 1;
}

static D high(const DwnConfig* c, D l) {
    return l ? l + c->unit : c->first;
}

/* Copy only from intact flash to a RAM buffer before issuing commands.
 * In packed output the descriptor can have a different alignment in FM. */
static int copy(Work* w, D to, D from, D logical, D n, int retire) {
    D b = w->r.sites[1];
    while(n) {
        D m = n > sizeof w->buf ? sizeof w->buf : n;
        for(D i = 0; i < m; i++) {
            D x = logical + i;
            U v = w->s.f[from + i];
            if(x - w->r.q - 256 < 208) {
                v = !retire && x - b < 80 ? ((U*)&w->r)[x - b] : 255;
            }
            w->buf[i] = v;
        }
        if(writeFlash(w, to, w->buf, m)) {
            return 1;
        }
        from += m;
        to += m;
        logical += m;
        n -= m;
    }
    return 0;
}

static int restore(Work* w, D l, int retire) {
    D n = high(w->c, l) - l;
    return erase(w, l, n) || copy(w, l, w->s.u, l, n, retire);
}

/* search() verified the entire logical result before this read. The first
 * fragment may be a continuation with no header in the current sector. */
static int stage(Work* w) {
    Search* s = &w->s;
    D l = s->d, at = s->rest, k = s->jump, d = l, end = high(w->c, l);
    if(end > s->n) {
        end = s->n;
    }
    if(erase(w, s->u, w->c->unit)) {
        return 1;
    }
    while(d < end) {
        if(k) {
            D m = k < end - d ? k : end - d;
            if(copy(w, s->u + d - l, at - k, d, m, 0)) {
                return 1;
            }
            d += m;
            k = 0;
        } else {
            if(at > s->u - 140) {
                return 1;
            }
            const U* h = s->f + at;
            D size = read4(h + 4);
            if(size < 140 || size > s->u - at) {
                return 1;
            }
            if((h[20] == 241 && !h[21] ? h[31] : h[16]) == 255) {
                k = size;
            }
            at += size;
        }
    }
    return 0;
}

/* A warm restart retains the file tables. Match by ID since replacement
 * applets append at the end while their existing folders stay in place. */
static int handoff(Work* w) {
    const DwnConfig* c = w->c;
    if(H(c->init - 2) != 0x0d89) {
        return 0;
    }
    D ids = c->ids, folders = ids + 320, heap = c->ramEnd - 0x2800, mask = 1;
    for(D a = c->begin, end = a + w->r.n; a < end;) {
        D n = L(a + 4);
        if(n < 140 || n > end - a || n & 1 || L(a) != MAGIC) {
            return 1;
        }
        if(B(a + 16) == 255) {
            D j = 1;
            while(j < 32 && H(ids + j * 2) != 0xffff && H(ids + j * 2) &&
                  H(ids + j * 2) != H(a + 20)) {
                j++;
            }
            if(j == 32 || (mask & (1u << j)) || L(a + 8) > heap - c->ramBase) {
                return 1;
            }
            mask |= 1u << j;
            heap -= L(a + 8);
            H(ids + 2 * j) = H(a + 20);
            L(ids + 64 + 4 * j) = L(a + 16);
            L(ids + 192 + 4 * j) = L(a + 128);
            L(c->directory + 4 * j) = a;
        }
        a += n;
    }
    for(D j = 0; j < 32; j++) {
        D table = j ? L(folders + 8 * j) : folders + 256, files = j ? B(folders + 8 * j + 4) : 1;
        if(!(mask & (1u << j))) {
            L(c->directory + 4 * j) = 0;
        }
        if(files && (table < folders + 256 || table & 1 || table > heap - files * 72)) {
            return 1;
        }
        while(files--) {
            for(D k = 36; k < 52; k += 4) {
                L(table + k) = 0;
            }
            table += 72;
        }
    }
    L(c->startup - 8) = heap;
    H(c->init) = 0;
    B(c->progress) = 0;
    return 0;
}

/* The complete image is authoritative only if its CRC matches with
 * the FM reservation normalized. Test the retirement sector separately
 * because it may precede the last destination by many sectors. */
static int final(Work* w, D l, D h, int saved) {
    Search* s = &w->s;
    s->filled = s->crc.crc = s->crc.sampling = 0;
    if(h > s->n) {
        h = s->n;
    }
    add(s, 0, l);
    if(saved && w->r.sample == DWN_RECYCLE) {
        span(&s->crc, (const U*)w->r.sites, 0, 4);
        s->filled += 4;
        add(s, s->u + 4, h - l - 4);
    } else {
        add(s, saved ? s->u : l, h - l);
    }
    add(s, h, s->n - h);
    return s->crc.crc == s->want;
}

static int activate(Work* w) {
    D start = w->c->begin, end = start + w->r.n, last = start;
    for(;;) {
        D n = L(last + 4);
        if(n < 140 || n & 1 || n > end - last) {
            return 1;
        }
        if(n == end - last) {
            break;
        }
        last += n;
    }
    D magic = MAGIC;
    if(writeFlash(w, last - start, &magic, 4)) {
        return 1;
    }
    for(D a = start; a < last; a += L(a + 4)) {
        if(H(a + 20) == H(last + 20) && B(a + 16) == 255) {
            U removed = 254;
            if(writeFlash(w, a - start + 16, &removed, 1)) {
                return 1;
            }
        }
    }
    return 0;
}

__attribute__((section(".entry"))) int Resume(const DwnRecord* record, const D* bounds) {
    const DwnConfig* c = (const DwnConfig*)(((uintptr_t)bounds | 8191u) + 1 - 96);
    D top = (uintptr_t)bounds < 0x404000 ? 0x40000 : 0x80000;
    if(FM_HARDWARE && top != FM_RAM_END) {
        return 1;
    }
    Work* w = (Work*)(uintptr_t)(top - 0x2800);
    Search* s = &w->s;
    init(&s->crc);
    if(feed(&s->crc, (const U*)c, 60, 0) != c->checksum || c->ramEnd != top ||
       (FM_HARDWARE && c->width != FM_BUS_WIDTH) ||
       c->begin != bounds[0] || c->end != bounds[1]) {
        return 1;
    }
    w->c = c;
    /* Reuse one workspace and stack frame across repair and compaction. */
startPlan:
    for(D i = 0; i < 80; i++) {
        ((U*)&w->r)[i] = ((const U*)record)[i];
    }
    DwnRecord* r = &w->r;
    D unit = c->unit, u = c->end - c->begin - unit, n = r->n, b = r->sites[1];
    D oldEnd = r->oldEnd & ~DWN_KEEP_RAM;
    if(n > oldEnd || oldEnd > u || n < 464 || r->q > n - 464 || b != ((r->q + 383) & ~127u) ||
       (n | r->q) & 1) {
        return 1;
    }
    D l = b < c->first ? 0 : c->first + ((b - c->first) & ~(unit - 1)), h = high(c, l);
    s->f = (const U*)(uintptr_t)c->begin;
    s->u = u;
    s->n = n;
    s->q = r->q;
    s->want = r->crc;
    s->sample = r->sample & 32767;

    /* Count verified output and discarded tail bytes. Reserve the final
     * two steps for descriptor retirement and scratch cleanup. Draw only
     * between flash commands, with the array readable. */
    D total = oldEnd + 2 * unit;
    RecoveryDisplay(top, 0, total, true);

    /* A cut during the last restore may leave only the normalized bytes
     * torn. Replay a verified retirement copy in that case too. */
    int clean = 1;
    for(D a = b; a < b + 80; a++) {
        if(s->f[a] != 255) {
            clean = 0;
        }
    }
    if(!final(w, l, h, 0) || (!clean && !same(w, b))) {
        if(same(w, u + b - l) && final(w, l, h, 1)) {
            if(restore(w, l, 1) ||
               (r->sample == DWN_RECYCLE && writeFlash(w, l, r->sites, 4))) {
                return 1;
            }
        } else if(r->sample == DWN_RECYCLE) {
            /* Never interpret a damaged retirement copy as activation. */
            return 1;
        } else if(r->sample & DWN_INSTALL) {
            if(activate(w)) {
                return 1;
            }
        } else {
            for(;;) {
                if(searchBounded(s, s->f, u, c->first, unit, n, r->q, r->crc, oldEnd) != 1) {
                    return 1;
                }
                if(s->saved) {
                    if(restore(w, s->l, 0)) {
                        return 1;
                    }
                } else if(s->d == n) {
                    break;
                } else if(stage(w) || restore(w, s->d, 0)) {
                    return 1;
                }
                D done = s->saved ? s->d : high(c, s->d);
                RecoveryDisplay(top, done < n ? done : n, total, false);
            }
        }
    }
    if(!final(w, l, h, 0)) {
        return 1;
    }
    RecoveryDisplay(top, n, total, false);
    /* Erase obsolete full sectors. A final partial sector may still have
     * deleted extents even if its live prefix already matched. */
    D last = n <= c->first ? 0 : c->first + ((n - 1 - c->first) & ~(unit - 1));
    D end = high(c, last);
    for(D a = end; a < oldEnd; a += unit) {
        if(erase(w, a, unit)) {
            return 1;
        }
        if(a + unit < oldEnd) {
            RecoveryDisplay(top, a + unit, total, false);
        }
    }
    for(D a = n; a < end; a++) {
        if(s->f[a] != 255) {
            if(erase(w, u, unit) || copy(w, u, last, last, n - last, 0) || restore(w, last, 0)) {
                return 1;
            }
            break;
        }
    }
    RecoveryDisplay(top, oldEnd, total, false);
    /* The publisher checked the complete active catalog before moving
     * anything. Leave bindings, A5, reservations and warm markers alone. */
    if(!(r->oldEnd & DWN_KEEP_RAM) && handoff(w)) {
        return 1;
    }
    if(same(w, b)) {
        if(erase(w, u, unit) || copy(w, u, l, l, h - l, 0) || !same(w, u + b - l) ||
           !final(w, l, h, 1) || restore(w, l, 1)) {
            return 1;
        }
    }
    for(D a = b; a < b + 80; a++) {
        if(s->f[a] != 255) {
            return 1;
        }
    }
    RecoveryDisplay(top, oldEnd + unit, total, false);
    if(erase(w, u, unit)) {
        return 1;
    }
    RecoveryDisplay(top, total, total, false);
    /* Scratch no longer owns a committed record. Lost or stale RAM
     * ends at a clean repair. Publish the verified move commit last,
     * so a reset after that point follows normal compaction recovery. */
    const DwnRecord* next = DWN_NEXT(top);
    if(r->sample == DWN_RECYCLE && next->magic == DWN_MAGIC &&
       next->sample < DWN_INSTALL && next->sites[0] == b && next->commit == r->commit &&
       next->checksum == r->sites[2] && feed(&s->crc, (const U*)next, 74, 0) == next->checksum) {
        if(writeFlash(w, b, next, 78) || writeFlash(w, b + 78, &next->commit, 2)) {
            return 1;
        }
        record = next;
        goto startPlan;
    }
    return 0;
}
