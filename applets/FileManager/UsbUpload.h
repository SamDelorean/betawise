#ifndef FILE_MANAGER_USB_UPLOAD_H
#define FILE_MANAGER_USB_UPLOAD_H
#include <stdint.h>
int UsbUploadBegin(uint16_t id);
int UsbUploadWrite(const uint8_t* bytes, uint16_t count);
int UsbUploadFinish(void);
void UsbUploadReset(void);
#endif
