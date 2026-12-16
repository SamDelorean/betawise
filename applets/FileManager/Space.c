#include "os3k.h"
#include "Usb.h"
#include "UsbFiles.h"
#include "Space.h"
#include "AppletWalk.h"
static uint32_t Read32(uint32_t address) {
    uint32_t value = 0;
    for(unsigned i = 0; i < 4; ++i) {
        value = (value << 8) | UsbFilesMemoryByte(address + i);
    }
    return value;
}
void SpaceRead(SpaceInfo* info) {
    *info = (SpaceInfo){0};
    /* UsbRecover qualifies the ROM before the first browser redraw, even if
     * controller takeover later fails. No probe or flash command is issued. */
    uint8_t model = UsbStorageModel();
    if(model != 1 && model != 2) {
        return;
    }
    const UsbLayout* native = UsbFilesLayout();
    AppletLayout layout = native->applets;
    uint32_t base = layout.ramBase, top = layout.ramTop;
    uint32_t heap = Read32(native->folders + 0x260c);
    if(heap >= base && heap <= top) {
        info->ramTotal = top - base;
        /* Cached-open mode only counts slack in the current file. Closing the
         * cache selects the global read-only query; it does not move files. */
        FileClose();
        info->ramFree = FileGetFreeSpace();
        info->ramKnown = info->ramFree <= info->ramTotal;
    }
    info->romTotal = layout.end - layout.begin;
    uint32_t append;
    if(!AppletWalkTail(&layout, &append)) {
        return;
    }
    info->romFree = append ? layout.end - append : 0;
    info->romKnown = true;
}
