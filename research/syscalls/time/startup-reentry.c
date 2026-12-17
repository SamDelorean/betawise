/* Guarded timer fixture plus a qualified private system-settings probe.
 * Public AppletSendMessage rejects index zero; the original system handler
 * is called separately to verify the native startup-setting record. */
#define BwProcessMessage TimerMessages
#include "timer-focus.c"
#undef BwProcessMessage

volatile uint32_t startupWanted, startupRead, startupDispatched;
void BwProcessMessage(Message_e message, uint32_t param, uint32_t* status) {
    if(message == MSG_CHAR && param == 't') {
        struct Request {
            uint16_t flags, type, id, length;
            void* data;
        } request;
        _Static_assert(sizeof(request) == 12, "native settings request");
        uint16_t wanted = startupWanted;
        uint32_t result = 0;
        request = (struct Request){0, 0x8002, 0x400E, 2, &wanted};
        startupDispatched = AppletSendMessage(0, MSG_SETTINGS_WRITE,
                                            (uint32_t)&request, &result);
        /* Neo 3.15 system applet entry; private diagnostic, not an SDK API. */
        typedef void (*SystemHandler)(Message_e, uint32_t, uint32_t*);
        SystemHandler system = (SystemHandler)(uintptr_t)0x4100A0;
        system(MSG_SETTINGS_WRITE, (uint32_t)&request, &result);
        wanted = 0;
        request = (struct Request){0x29, 0x8002, 0x400E, 2, &wanted};
        system(MSG_SETTINGS_READ, (uint32_t)&request, &result);
        startupRead = request.length == 2 && request.data ?
                      *(uint16_t*)request.data : UINT32_MAX;
        *status = 0;
        return;
    }
    TimerMessages(message, param, status);
}
