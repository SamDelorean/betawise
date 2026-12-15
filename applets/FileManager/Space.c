#include "os3k.h"
#include "Usb.h"
#include "UsbFiles.h"
#include "Space.h"
#include "AppletWalk.h"
#ifndef SPACE_HOST
#include "os3k_applet_internal.h"
#endif

static uint32_t Read32(uint32_t address) {
    uint32_t value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        value = (value << 8) | UsbFilesMemoryByte(address + i);
    }
    return value;
}
#ifndef SPACE_HOST
static bool DiscoverAppletLayout(uint8_t model, AppletLayout* layout) {
    const AppletHeader_t* system;
    uint32_t index;
    if(!_OS3K_AppletLookupById(0, &system, &index) || index != 0) {
        return false;
    }
    return AppletWalkDiscover(model == 2 ? 0x410000 : 0x4C0000, model == 2 ? 0x470000 : 0x500000,
                              (uint32_t)system, layout);
}
#else
extern bool SpaceReadLayout(uint8_t model, AppletLayout* layout);
#define DiscoverAppletLayout SpaceReadLayout
#endif

void SpaceRead(SpaceInfo* info) {
    *info = (SpaceInfo){0};
    /* UsbRecover qualifies the ROM before the first browser redraw, even if
     * controller takeover later fails. No probe or flash command is issued. */
    uint8_t model = UsbStorageModel();
    if(model != 1 && model != 2) {
        return;
    }
    uint32_t base = model == 2 ? 0x1509Cu : 0x4558u;
    uint32_t top = model == 2 ? 0x7D800u : 0x3D800u;
    uint32_t heap = Read32(model == 2 ? 0x35DEu : 0x354Eu);
    if(heap >= base && heap <= top) {
        info->ramTotal = top - base;
        /* Cached-open mode only counts slack in the current file. Closing the
         * cache selects the global read-only query; it does not move files. */
        FileClose();
        info->ramFree = FileGetFreeSpace();
        info->ramKnown = info->ramFree <= info->ramTotal;
    }
    AppletLayout layout;
    if(!DiscoverAppletLayout(model, &layout)) {
        return;
    }
    info->romTotal = layout.end - layout.begin;
    uint32_t append;
    if(!AppletWalkTail(&layout, &append)) {
        return;
    }
    info->romFree = append ? layout.end - append : 0;
    info->romKnown = true;
}
