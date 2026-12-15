#ifndef BOOTSTRAP_PROTOCOL_H
#define BOOTSTRAP_PROTOCOL_H
/* Emulator-only proof of concept. No installable artifact or device installer. */
typedef unsigned char U8;
typedef unsigned short U16;
typedef unsigned int U32;
#define RAM_ENTRY 0x20000u
#define OBSERVER 0x1F000u
#define COMMIT 0x434F4D54u
#define MAGIC 0x46524A31u
#ifdef NEO
#define MODEL 2u
#define JOURNAL 0x7E0000u
#define SCRATCH 0x7F0000u
#define TARGET 0x470000u
#define LENGTH 0x10000u
#define ORIGINAL 0x46FF98u
#else
#define MODEL 1u
#define JOURNAL 0x480000u
#define SCRATCH 0x4A0000u
#define TARGET 0x408000u
#define LENGTH 0x18000u
#define ORIGINAL 0x4FFF98u
#endif
/* Two mutable words are excluded from header CRC: commit and done. */
typedef struct {
    U32 magic, model, target, length, source, payloadCrc;
    U32 entry, capsuleLength, capsuleCrc, headerCrc, commit, done;
} Transaction;

static __attribute__((noinline)) U32 Checksum(const volatile U8* p, U32 length) {
    U32 crc = 0xFFFFFFFFu;
    while(length--) {
        crc ^= *p++;
        for(U16 bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((0u - (crc & 1)) & 0xEDB88320u);
        }
    }
    return ~crc;
}
#endif
