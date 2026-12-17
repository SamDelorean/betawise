#ifndef FILE_MANAGER_USB_NEO_H
#define FILE_MANAGER_USB_NEO_H
#include <stdbool.h>
#include <stdint.h>

/* Only after the Neo 3.15 ROM and hardware-backend guard has passed. */
bool UsbNeoStart(void);
bool UsbNeoStop(void);
/* 1: detached our retained hook; 0: fresh native state; -1: foreign owner. */
int UsbNeoRecover(void);
uint16_t UsbNeoPoll(void);
void UsbNeoReset(void);
void UsbNeoConfigure(bool configured);
bool UsbNeoFull(uint8_t endpoint);
uint8_t UsbNeoLast(uint8_t endpoint);
uint8_t UsbNeoReceive(uint8_t endpoint, uint8_t* bytes);
void UsbNeoTransmit(uint8_t endpoint, const uint8_t* bytes, uint8_t count);
void UsbNeoClear(uint8_t endpoint);
void UsbNeoStall(uint8_t endpoint, bool stalled);
void UsbNeoAddress(uint8_t address);
void UsbNeoBeginSetup(const uint8_t* setup);
void UsbNeoControlInDone(void);
void UsbNeoStatusIn(void);
#endif
