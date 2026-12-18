/* Execute the production RAM worker with a cuttable NOR model under qemu-m68k.
 * This test runs as a Linux process. It never accesses device hardware. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include "DwnWorker.c"

enum { unit = 1024, scratch = 6 * unit, base = 0x408000 };

static U* const f = (U*)base;
static U original[scratch + unit], expected[scratch];
static DwnRecord r, move;
static U repaired[scratch];
static bool chain, losePlan;
static D boundsAddr = 0x403a00;
static int cut, ops, blankCut;
static D uncertain, erases;
static U warm[0x3000];
static D progress, maximum;

void RecoveryDisplay(uint32_t top, uint32_t done, uint32_t total, bool initialize) {
    assert(top == 0x40000 && total && done <= total);
    if(initialize) {
        assert(!done && (!maximum || (chain && progress == maximum)));
        progress = 0;
        maximum = total;
    }
    assert(total == maximum && done >= progress);
    progress = done;
}

static D crc(const void* p, D n) {
    Cache c;
    init(&c);
    return feed(&c, p, n, 0);
}

int32_t FlashWorker(FlashCommand* cmd) {
    U *to = (U*)cmd->address, *from = (U*)cmd->source;
    D n = cmd->length;
    assert(to >= f && to + n <= f + sizeof original);
    int torn = ++ops == cut;
    if(cmd->operation == 2) {
        assert(!((to - f) % unit) && n == unit);
        D bit = 1u << ((to - f) / unit);
        erases |= bit;
        if(torn) {
            uncertain |= bit;
            memset(to, 255, blankCut ? n : n / 2);
        } else {
            uncertain &= ~bit;
            memset(to, 255, n);
        }
    } else {
        /* A blank-looking interruption is still unsafe to program. */
        assert(!(uncertain & (1u << ((to - f) / unit))));
        for(D i = 0; i < (torn ? n / 2 : n); i++) {
            assert((to[i] & from[i]) == from[i]);
            to[i] = from[i];
        }
    }
    return torn;
}

static int boot(int where) {
    erases = progress = maximum = 0;
    ops = 0;
    cut = where;
    memset((void*)0x3d800, 0x55, 2048);
    if(chain && !losePlan) {
        *DWN_NEXT(0x40000) = move;
    }
    const DwnRecord* found = NULL;
    for(D x = 0; x < sizeof original; x += 128) {
        if(!memcmp(f + x, &r, sizeof r) || (chain && !memcmp(f + x, &move, sizeof move))) {
            found = (const DwnRecord*)(f + x);
        }
    }
    if(!found) {
        if(memcmp(f, expected, scratch)) {
            /* Between commits only the new unpublished slot may differ. */
            assert(chain);
            D site = move.sites[0];
            assert(!memcmp(f, repaired, site));
            assert(!memcmp(f + site + 80, repaired + site + 80, scratch - site - 80));
            assert(H(f + site + 78) != move.commit);
        }
        return 0;
    }
    for(unsigned j = 0; j < 2; j++) {
        const DwnPart* p = &found->part[j];
        int ok = 0;
        for(int k = 0; k < 3; k++) {
            if(crc(f + p->source[k], p->length) == p->crc) {
                ok = 1;
            }
        }
        assert(ok);
    }
    int repairing = found->sample == DWN_RECYCLE;
    int result = Resume(found, (D*)boundsAddr);
    if(r.oldEnd & DWN_KEEP_RAM) {
        assert(!memcmp(warm, (void*)0x31000, sizeof warm));
    }
    assert(maximum && (result ? (chain || progress != maximum) : progress == maximum));
    assert(!result || (cut > 0 && ops == cut));
    if(!result) {
        assert(!uncertain);
        assert(erases & (1u << (scratch / unit)));
        const U* want = chain && repairing && losePlan ? repaired : expected;
        assert(!memcmp(f, want, scratch));
    }
    return result;
}

static void CheckCuts(void) {
    memcpy(f, original, sizeof original);
    uncertain = 0;
    boot(0);
    int total = ops, retries = 0;
    U interrupted[sizeof original], ram[0x3000];
    for(int i = 1; i <= total; i++) {
        for(blankCut = 0; blankCut <= 1; blankCut++) {
            memcpy(f, original, sizeof original);
            uncertain = 0;
            assert(boot(i));
            /* Repeat the erase faults with all FF. Program cuts are
             * identical in both runs, so enumerate their retries once. */
            if(blankCut && !uncertain) {
                continue;
            }
            D pending = uncertain;
            memcpy(interrupted, f, sizeof interrupted);
            memcpy(ram, (void*)0x31000, sizeof ram);
            if(chain) {
                losePlan = true;
                boot(0);
                losePlan = false;
                memcpy(f, interrupted, sizeof interrupted);
                memcpy((void*)0x31000, ram, sizeof ram);
                uncertain = pending;
            }
            boot(0);
            int again = ops;
            for(int j = 1; j <= again; j++) {
                memcpy(f, interrupted, sizeof interrupted);
                memcpy((void*)0x31000, ram, sizeof ram);
                uncertain = pending;
                assert(boot(j));
                boot(0);
                retries++;
            }
        }
    }
    printf("PASS %d cut points and %d recovery cuts\n", total, retries);
}

static void layout(D gap, D q, int install, int keep, D orphan) {
    D p = q + gap;
    D sizes[] = {gap, q, 1820, 140, orphan ? 0 : 152, 1640};
    memset(original, 255, sizeof original);
    memset(expected, 255, sizeof expected);
    D x = 0, y = 0;
    for(unsigned i = 0; i < 6; i++) {
        D len = sizes[i];
        if(!len) {
            continue;
        }
        U* h = original + x;
        memset(h, 10 + i, len);
        L(h) = MAGIC;
        L(h + 4) = len;
        L(h + 8) = 256;
        L(h + 128) = 0;
        B(h + 16) = i == 0 || i == 3 || i == 4 ? 254 : 255;
        H(h + 20) = i == 2 ? DWN_ID : i == 3 ? 0xf100 : 100 + i;
        if(i == 3) {
            h[31] = 255;
        }
        if(keep && i == 5) {
            /* Only an archive follows the hole. Both executables stay put. */
            h[16] = 254;
            H(h + 20) = 0xf100;
            h[31] = 255;
        }
        L(h + len - 4) = FOOT;
        if(i == 2) {
            memset(h + 256, 255, 208);
        }
        if(install || (i != 0 && i != 4)) {
            memcpy(expected + y, h, len);
            y += len;
        }
        x += len;
    }
    if(orphan) {
        /* No deleted entries. Only an interrupted gzip upload needs
         * reclaiming, either a torn size or a partially written payload. */
        assert(x == y && x + orphan <= scratch);
        if(orphan == 8) {
            L(original + x + 4) = 0x0000fffe;
        } else {
            L(original + x + 4) = orphan;
            L(original + x + 8) = 0;
            memset(original + x + 136, 0x35, orphan / 2);
        }
        x += orphan;
    }
    r = (DwnRecord){
        .magic = DWN_MAGIC, .oldEnd = x, .q = q, .n = y, .crc = crc(expected, y), .commit = 255};
    U sample[4] = {expected[0], expected[1], expected[4096], expected[4097]};
    r.sample = crc(sample, y > 4096 ? 4 : 2) & 32767;
    for(int i = 0; i < 2; i++) {
        r.sites[i] = ((i ? q : p) + 383) & ~127u;
        r.sites[i + 2] = scratch + r.sites[i] % unit;
    }
    for(D i = 0, j = 0; i < 2 && j < 900; i++) {
        D a = q + 464 + j, b = p + 464 + j, n = unit - a % unit;
        if(n > 900 - j) {
            n = 900 - j;
        }
        r.part[i] = (DwnPart){{b, a, scratch + a % unit}, crc(original + b, n), n};
        j += n;
    }
    if(install) {
        memset(original + x - 1640, 255, 4);
        r.sample = DWN_INSTALL;
    }
    if(keep) {
        r.oldEnd |= DWN_KEEP_RAM;
        memcpy(warm, (void*)0x31000, sizeof warm);
    }
    r.checksum = crc(&r, 74);
    memcpy(original + r.sites[0], &r, 80);
    printf("gap=%u FM=%u orphan=%u, ", gap, q, orphan);
    CheckCuts();
}

/* Model the publication order independently of the RAM worker. At
 * every precommit cut the old sector must survive another interrupted
 * scratch erase and a retry. The first four bytes cannot form native
 * magic, even when the descriptor itself starts at the scanner gate. */
static void CheckStaging(D width) {
    D site = r.sites[3];
    for(D cutAt = 0; cutAt <= unit + offsetof(DwnRecord, commit); cutAt += width) {
        memcpy(f, original, scratch);
        memset(f + scratch, 255, unit);
        D staged = cutAt < unit ? cutAt : unit;
        memcpy(f + scratch, original + scratch, staged);
        memset(f + site, 255, sizeof r);
        if(cutAt > unit) {
            memcpy(f + site, &r, cutAt - unit);
        }
        assert(L(f + scratch) != MAGIC);
        assert(H(f + site + 78) != r.commit);
        memset(f + scratch, 255, unit / 2);
        assert(!memcmp(f, original, scratch));
        memset(f + scratch, 255, unit);
        assert(!memcmp(f, original, scratch));
    }
}

static void CheckRecycle(D q, int install) {
    /* A live applet or continuation starts the sector. Exercise a split
     * worker, a split reservation and a record at the start of a sector. */
    for(D i = 0; i < scratch; i++) {
        expected[i] = (U)(i * 19 + 7);
    }
    L(expected) = MAGIC;
    memset(expected + q + 256, 255, 208);
    memcpy(original, expected, scratch);
    D site = (q + 383) & ~127u, low = site & ~(unit - 1);
    D end = low + unit;
    if(end < q + 464) {
        end += unit;
    }
    DwnRecord old = {.magic = DWN_MAGIC, .sample = install ? DWN_INSTALL : 123};
    memcpy(original + site, &old, 78);
    memcpy(original + scratch, expected + low, unit);
    memset(original + scratch, 255, 4);
    r = (DwnRecord){.magic = DWN_MAGIC, .oldEnd = end | DWN_KEEP_RAM, .q = q,
                    .n = end, .crc = crc(expected, end), .sample = DWN_RECYCLE,
                    .commit = install ? 0 : 255};
    r.sites[0] = site == low ? ~0u : L(expected + low);
    r.sites[1] = site;
    r.sites[2] = r.sites[3] = scratch + site - low;
    for(D i = 0, j = 0; j < 900; i++) {
        D start = q + 464 + j;
        D length = unit - start % unit;
        if(length > 900 - j) {
            length = 900 - j;
        }
        r.part[i] = (DwnPart){{start, start, scratch + start % unit},
                              crc(expected + start, length), length};
        j += length;
    }
    r.checksum = crc(&r, 74);
    memcpy(original + r.sites[3], &r, sizeof r);
    memcpy(warm, (void*)0x31000, sizeof warm);
    CheckStaging(install ? 2 : 1);
    printf("recycle FM=%u install=%d, ", q, install);
    CheckCuts();
}

/* The preceding stationary layout has a real deleted entry. Turn its
 * normal publication into a scratch repair followed by that exact move. */
static void CheckContinuation(void) {
    chain = true;
    move = r;
    D site = move.sites[0], low = site & ~(unit - 1), end = low + unit;
    memcpy(repaired, original, scratch);
    memset(repaired + site, 255, sizeof r);
    memcpy(original + scratch, repaired + low, unit);
    memset(original + scratch, 255, 4);
    memset(original + site, 0, 78);
    memset(original + site + 78, 255, 2);
    r.oldEnd = end | DWN_KEEP_RAM;
    r.n = end;
    r.crc = crc(repaired, end);
    r.sites[0] = site == low ? ~0u : L(repaired + low);
    r.sites[2] = move.checksum;
    r.sample = DWN_RECYCLE;
    r.checksum = crc(&r, 74);
    memcpy(original + r.sites[3], &r, sizeof r);
    printf("repair and compact, ");
    CheckCuts();
    chain = false;
}

int main(void) {
    assert(mmap((void*)0x30000, 0x10000, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) ==
           (void*)0x30000);
    assert(mmap((void*)0x400000, 0x10000, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) ==
           (void*)0x400000);
    DwnConfig* c = (DwnConfig*)(0x404000 - 96);
    c->begin = L(boundsAddr) = base;
    c->end = L(boundsAddr + 4) = base + sizeof original;
    c->first = c->unit = unit;
    c->ramEnd = 0x40000;
    c->init = 0x31000;
    c->checksum = crc(c, 60);
    c->directory = 0x32000;
    c->ids = 0x32100;
    c->startup = 0x33000;
    c->progress = 0x33100;
    c->checksum = crc(c, 60);
    layout(152, 0, 0, 0, 0);
    layout(256, 512, 0, 0, 0);
    layout(300, 1022, 0, 0, 0);
    layout(1152, 384, 0, 0, 0);
    layout(0, 750, 0, 0, 0);
    H(c->init - 2) = 0xd89;
    memset((void*)c->ids, 255, 64);
    H(c->ids + 2) = 101;
    H(c->ids + 4) = DWN_ID;
    H(c->init) = 0x2675;
    B(c->progress) = 0x9a;
    layout(0, 750, 0, 1, 0);
    CheckContinuation();
    layout(0, 494, 0, 1, 8);
    layout(0, 482, 0, 1, 1500);
    CheckRecycle(0, 0);
    CheckRecycle(512, 1);
    CheckRecycle(600, 0);
    CheckRecycle(750, 1);
    CheckRecycle(1022, 0);
    layout(0, 750, 1, 0, 0);
    assert(H(c->ids + 6) == 105 && L(c->directory + 12) == base + r.n - 1640);
    assert(L(c->startup - 8) == 0x3d800 - 3 * 256);
}
