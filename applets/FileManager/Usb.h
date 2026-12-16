#ifndef FILE_MANAGER_USB_H
#define FILE_MANAGER_USB_H

#include <stdbool.h>
#include <stdint.h>

#define FILE_MANAGER_ID 0xA1F1

/* Exclusive foreground session. Call before cable attachment; do not pump the
 * native external-link workflow between Start and Stop. AS3000 3.01 / Neo 3.15 (ISP1763). */
uint8_t UsbPacketSize(void);
/* Fingerprint-qualified storage layout: 0 unknown, 1 AS3000, 2 Neo 3.15. */
uint8_t UsbStorageModel(void);
/* Reconcile retained software/files with current hardware on focus entry. */
bool UsbRecover(void);
bool UsbStart(bool ptp, bool writable);
void UsbPoll(void);
void UsbStop(void);
bool UsbActive(void);
/* Bulk producer and both FIFOs are empty after the final host acknowledgement. */
bool UsbTransferDrained(void);
bool UsbIsPtp(void);
bool UsbWritable(void);
bool UsbRawEnabled(void);
void UsbSetRawEnabled(bool enabled);
const char* UsbErrorMessage(void);

#endif
