#include "Protocol.h"

/* Called from a SmallROM-local wrapper with interrupts masked and the vendor
 * stack/registers saved. No A5, syscall, main-ROM code or writable global. */
U32 BootstrapCheck(void) {
    *(volatile U32*)(OBSERVER + 16) = 0x424F4F54u;
    const volatile Transaction* t = (const volatile Transaction*)JOURNAL;
    /* A commit is written/verified before any source-sector mutation. A torn
     * uncommitted record therefore cannot authorize an erase. */
    if(t->commit != COMMIT) {
        /* Empty journal is inactive. A nonempty torn record is fail-closed:
         * this prototype enters the original vendor updater for inspection. */
        const volatile U8* bytes = (const volatile U8*)t;
        for(U32 i = 0; i < sizeof *t; ++i) {
            if(bytes[i] != 0xFF) {
                return 1;
            }
        }
        return 0;
    }
    if(t->magic != MAGIC || t->model != MODEL || t->target != TARGET || t->length != LENGTH ||
       t->source != SCRATCH || t->entry != RAM_ENTRY || !t->capsuleLength ||
       t->capsuleLength > 8192 || (t->capsuleLength & 1) ||
       Checksum((const volatile U8*)t, 36) != t->headerCrc) {
        return 1;
    }
    if(t->done == 0) {
        return 0;
    }
    if(Checksum((const volatile U8*)(JOURNAL + 256), t->capsuleLength) != t->capsuleCrc ||
       Checksum((const volatile U8*)SCRATCH, LENGTH) != t->payloadCrc) {
        return 1;
    }
    volatile U8* ram = (volatile U8*)RAM_ENTRY;
    for(U32 i = 0; i < t->capsuleLength; ++i) {
        ram[i] = *(const volatile U8*)(JOURNAL + 256 + i);
    }
    if(Checksum(ram, t->capsuleLength) != t->capsuleCrc) {
        return 1;
    }
    /* Capsule has an independent fixed-address ABI and executes entirely in
     * RAM while NOR is non-array. It returns only after returning to array. */
    return ((U32(*)(void))RAM_ENTRY)();
}
