#ifndef MTP_H
#define MTP_H
#include <stdint.h>
int MtpHasOutput(void);
int MtpHasEvent(void);
int MtpInit(void);
void MtpReset(void);
/* Forget volatile transport/editor pointers without touching native files. */
void MtpForget(void);
int MtpCanReceive(void);
void MtpReceive(const uint8_t*, uint8_t);
int MtpTransmit(uint8_t*);
int MtpEvent(uint8_t*);
unsigned MtpPhase(void);
#endif
