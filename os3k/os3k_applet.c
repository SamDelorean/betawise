#include "os3k_applet_internal.h"
#include <stddef.h>

/* Capture A0 immediately: a C call through the scalar-return declarations
 * intentionally exposes only D0. The ordinary stub call is essential because
 * the A-line handler returns to its caller, not to the following instruction.
 * Function addresses use the compiler's relative-address machinery.
 */
static bool LookupAppletById(uint16_t id, const AppletHeader_t** output, uint32_t* index,
                             const AppletHeader_t* const** directory) {
    register uint32_t result __asm__("d0");
    register const AppletHeader_t* header __asm__("a0");
    register const AppletHeader_t* const* table __asm__("a1");
    if(output) {
        *output = NULL;
    }
    if(index) {
        *index = 0;
    }
    if(directory) {
        *directory = NULL;
    }
    __asm__ volatile("move.l %3,-(%%sp)\n\t"
                     "jsr (%4)\n\t"
                     "addq.l #4,%%sp"
                     : "=d"(result), "=a"(header), "=a"(table)
                     : "d"((uint32_t)id), "a"(AppletFindById)
                     : "d1", "cc", "memory");
    /* D0=0 means either System or failure. A1 remains the directory base.
     * Verify membership before dereferencing A0: on failure it may still be
     * the syscall entry or the last nonmatching header. Never use its mere
     * nonzeroness as evidence of success. Both secondary registers and the
     * slot-zero path are qualified against the original lookup routines. */
    if(result >= 32 || !table || ((uintptr_t)table & 1) || !header || ((uintptr_t)header & 1) ||
       table[result] != header || header->signature != 0xC0FFEEADu || header->id != id) {
        return false;
    }
    if(output) {
        *output = header;
    }
    if(index) {
        *index = result;
    }
    if(directory) {
        *directory = table;
    }
    return true;
}

bool _OS3K_AppletLookupById(uint16_t id, const AppletHeader_t** header, uint32_t* index) {
    return LookupAppletById(id, header, index, NULL);
}

const AppletHeader_t* const* _OS3K_AppletDirectory(void) {
    const AppletHeader_t* const* table = NULL;
    return LookupAppletById(0, NULL, NULL, &table) ? table : NULL;
}

const AppletHeader_t* _OS3K_AppletHeaderById(uint16_t id) {
    const AppletHeader_t* header;
    if(!id || !_OS3K_AppletLookupById(id, &header, NULL)) {
        return NULL;
    }
    return header;
}

const AppletHeader_t* _OS3K_AppletHeaderByIndex(uint32_t index) {
    if(!index || index >= 32) {
        return NULL;
    }
    const AppletHeader_t* const* table = _OS3K_AppletDirectory();
    if(!table) {
        return NULL;
    }
    const AppletHeader_t* header = table[index];
    if(!header || ((uintptr_t)header & 1) || header->signature != 0xc0ffeeadu || !header->id) {
        return NULL;
    }
    return header;
}

uint32_t AppletGetFlags(uint32_t index) {
    const AppletHeader_t* header = _OS3K_AppletHeaderByIndex(index);
    return header ? header->flags : 0;
}

uint16_t AppletGetId(uint32_t index) {
    const AppletHeader_t* header = _OS3K_AppletHeaderByIndex(index);
    return header ? header->id : 0;
}
