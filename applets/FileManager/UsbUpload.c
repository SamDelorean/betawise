#include "os3k.h"
#include "UsbUpload.h"

static uint16_t g_file;
static uint32_t g_received;
void UsbUploadReset(void) { g_file = 0; g_received = 0; }
int UsbUploadBegin(uint16_t id) {
    UsbUploadReset();
    if(FileOpen(id, FILE_OPEN_KEEP_POSITION) < 0 || FileSetCurrentLength(0) != 0)
        return -1;
    g_file = id;
    return 0;
}
int UsbUploadWrite(const uint8_t* bytes, uint16_t count) {
    if(!g_file) return -1;
    /* Logical length remains zero, so unused capacity is the full allocation. */
    uint32_t capacity = FileGetUnusedCapacity(g_file);
    /* Reacquire after native calls: the allocator may relocate backing RAM.
     * No native call or allocation occurs while this pointer is in use. */
    uint8_t* data = FileBindState(g_file, NULL, NULL, NULL, NULL);
    if(!data || g_received > capacity || count > capacity - g_received)
        return -1;
    memcpy(data + g_received, bytes, count);
    g_received += count;
    return 0;
}
int UsbUploadFinish(void) {
    if(!g_file || FileOpen(g_file, FILE_OPEN_KEEP_POSITION) < 0 ||
       FileSetCurrentLength(g_received) != (int32_t)g_received)
        return -1;
    UsbUploadReset();
    return 0;
}
