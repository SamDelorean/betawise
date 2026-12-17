#ifndef FILE_MANAGER_USB_LAYOUT_H
#define FILE_MANAGER_USB_LAYOUT_H
#include "AppletWalk.h"

typedef struct {
    AppletLayout applets;
    uint32_t directory, folders, codeBegin, codeEnd;
    uint32_t stockCallback, callbackSlot, boardSelector, clipboardSlot;
    bool controller;
} UsbLayout;

/* No controller access, flash commands or writes to firmware state. */
bool UsbLayoutDiscover(uint32_t hardware, uint32_t directory, UsbLayout* out);
#endif
