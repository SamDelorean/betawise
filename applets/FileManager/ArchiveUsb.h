#ifndef FILE_MANAGER_ARCHIVE_USB_H
#define FILE_MANAGER_ARCHIVE_USB_H
#include "ArchiveRecord.h"
#define ARCHIVE_USB_STORAGE 0x20001u
#define ARCHIVE_USB_HANDLE 0x80000000u
void ArchiveUsbBegin(bool writable);
bool ArchiveUsbWritable(void);
uint32_t ArchiveUsbFree(void);
uint32_t ArchiveUsbRequired(void);
int32_t ArchiveUsbStart(const char* name, uint32_t size, uint32_t* handle);
int32_t ArchiveUsbWrite(const uint8_t* data, uint32_t bytes);
int32_t ArchiveUsbFinish(void);
void ArchiveUsbAbort(void);
int32_t ArchiveUsbDelete(const ArchiveRecord* record);
void ArchiveUsbForget(void);
bool ArchiveUsbReady(void);
uint32_t ArchiveUsbCount(void);
uint32_t ArchiveUsbCapacity(void);
/* Sequential enumeration uses a bounded cursor, not an array of handles. */
uint32_t ArchiveUsbHandle(uint32_t ordinal);
bool ArchiveUsbRecord(uint32_t handle, ArchiveRecord* record);
void ArchiveUsbName(const ArchiveRecord* record, char name[40]);
#endif
