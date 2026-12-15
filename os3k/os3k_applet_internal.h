#ifndef OS3K_APPLET_INTERNAL_H
#define OS3K_APPLET_INTERNAL_H
#include "os3k_applet.h"
/* Private adapters for secondary A0 results. Instruction bodies were verified
 * on AS3000 3.01, Neo 3.01 and Neo 3.15; these are not new firmware syscalls.
 * The pointer-only getters reject missing/zero IDs and missing/zero/out-of-range
 * indices. The explicit-success lookup below additionally supports System.
 */
/* Unlike the compatibility pointer getter below, this accepts System ID zero.
 * Returns success separately from the installed index (System is slot zero).
 * Optional outputs are cleared on failure. Uses A1 directory membership plus
 * the header signature/ID to disambiguate the native D0=0 result. */
bool _OS3K_AppletLookupById(uint16_t id, const AppletHeader_t** header, uint32_t* index);
const AppletHeader_t* const* _OS3K_AppletDirectory(void);
const AppletHeader_t* _OS3K_AppletHeaderById(uint16_t id);
const AppletHeader_t* _OS3K_AppletHeaderByIndex(uint32_t index);
#endif
