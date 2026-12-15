#ifndef FILE_MANAGER_APPLET_WALK_H
#define FILE_MANAGER_APPLET_WALK_H
#include <stdint.h>
#include <stdbool.h>

/* Read-only directory discovery. The caller must supply a mapped, qualified
 * main-ROM range; this is not permission to probe arbitrary CPU addresses. */
typedef struct {
    uint32_t begin, end, ramBase, ramTop, ramBudget;
    uint32_t appendRoutine, validatorRoutine;
} AppletLayout;

typedef enum { APPLET_WALK_TAIL, APPLET_WALK_STARTUP } AppletWalkMode;

typedef enum {
    APPLET_WALK_MORE,
    APPLET_WALK_INVALID,
    APPLET_WALK_FULL,
    APPLET_WALK_UNSAFE
} AppletWalkStop;

typedef struct {
    uint32_t address, size, ram, flags;
    uint16_t id;
    bool live;
} AppletWalkEntry;

typedef struct {
    uint32_t cursor, ramRemaining, liveBytes, deletedBytes, count;
    AppletWalkMode mode;
    AppletWalkStop stop;
} AppletWalkState;

bool AppletWalkDiscover(uint32_t codeBegin, uint32_t codeEnd, uint32_t systemHeader,
                        AppletLayout* layout);
void AppletWalkBegin(const AppletLayout* layout, AppletWalkMode mode, AppletWalkState* state);
bool AppletWalkNext(const AppletLayout* layout, AppletWalkState* state, AppletWalkEntry* entry);
/* The native append helper returns zero when less than its header window
 * remains. Unsafe metadata returns false instead of entering/faulting ROM. */
bool AppletWalkTail(const AppletLayout* layout, uint32_t* append);
#endif
