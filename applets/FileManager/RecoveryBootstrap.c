#include "RecoveryBootstrap.h"
#include <stddef.h>

static const RecoveryImage* ReadBankImage(const RecoveryBootstrapConfig* config, uint32_t bank) {
    const RecoveryImage* image = (const RecoveryImage*)(uintptr_t)(bank + 0x88);
    if(image->commit != RECOVERY_COMMIT) {
        return 0;
    }
    if(image->magic != RECOVERY_MAGIC || image->version ||
       image->bytes < RECOVERY_BOOT_PREFIX_BYTES || image->bytes > 0x10000 ||
       image->bytes > config->bankSize - 0x8c || image->bank0 != config->bank0 ||
       image->bank1 != config->bank1 || image->bankSize != config->bankSize ||
       image->base != 0x400000 || image->capacity != config->flashEnd - 0x400000 ||
       image->ramEnd != config->ramEnd || image->capsuleOffset < image->bytes ||
       (image->capsuleOffset & 1) || image->capsuleOffset > config->bankSize - 0x8c ||
       !image->capsuleLength || image->capsuleLength > 16384 || (image->capsuleLength & 1) ||
       image->capsuleLength > config->bankSize - 0x8c - image->capsuleOffset ||
       image->capsuleLength > config->ramEnd - config->ramEntry ||
       RecoveryEnvelopeCRC(image) != image->checksum) {
        return (const RecoveryImage*)1;
    }
    return image;
}

uint32_t RecoveryBootstrapCheck(const RecoveryBootstrapConfig* config) {
    if(config->magic != RECOVERY_BOOTSTRAP_MAGIC || config->version ||
       config->flashEnd <= 0x400000 || config->flashEnd > 0x800000 || config->original < 0x408000 ||
       config->original >= config->flashEnd || (config->original & 1) ||
       config->bankSize < 0x1000 || config->bankSize > 0x20000 || config->bank0 < 0x408000 ||
       config->bank0 >= config->bank1 || config->bankSize > config->bank1 - config->bank0 ||
       config->bank1 > config->flashEnd || config->bankSize > config->flashEnd - config->bank1 ||
       ((config->bank0 | config->bank1 | config->bankSize) & 1) || config->ramEnd > 0x80000 ||
       config->ramEntry < 0x4000 || config->ramEntry >= config->ramEnd ||
       config->ramEntry != config->ramEnd - 0x2000 || (config->ramEntry & 1) ||
       (config->observer && (config->observer < 0x400 || config->observer > config->ramEnd - 4 ||
                             (config->observer & 1))) ||
       RecoveryCRC(config, offsetof(RecoveryBootstrapConfig, checksum)) != config->checksum) {
        return 1;
    }
    if(config->observer) {
        *(volatile uint32_t*)(uintptr_t)config->observer = 0x424f4f54;
    }
    const RecoveryImage* firstBank = ReadBankImage(config, config->bank0);
    const RecoveryImage* secondBank = ReadBankImage(config, config->bank1);
    /* The current completed bank authorizes preparation/erase of its peer.
     * This survives a torn erase that leaves an old COMT word readable. */
    if((uintptr_t)firstBank == 1 && (uintptr_t)secondBank > 1 && secondBank->done == 0 &&
       secondBank->handoff == RECOVERY_RETIRING) {
        firstBank = 0;
    }
    if((uintptr_t)secondBank == 1 && (uintptr_t)firstBank > 1 && firstBank->done == 0 &&
       firstBank->handoff == RECOVERY_RETIRING) {
        secondBank = 0;
    }
    if((uintptr_t)firstBank == 1 || (uintptr_t)secondBank == 1) {
        return 1;
    }
    if(firstBank && secondBank &&
       ((firstBank->generation - secondBank->generation) == 0x80000000u ||
        (firstBank->generation == secondBank->generation &&
         (firstBank->checksum != secondBank->checksum || firstBank->done != secondBank->done ||
          firstBank->handoff != secondBank->handoff)))) {
        return 1;
    }
    const RecoveryImage* image = firstBank;
    if(!image || (secondBank && (int32_t)(secondBank->generation - image->generation) > 0)) {
        image = secondBank;
    }
    if(!image || (image->done == 0 &&
                  (image->handoff == RECOVERY_ACK || image->handoff == RECOVERY_RETIRING))) {
        return 0;
    }
    const RecoveryImage* previousImage = image == firstBank ? secondBank : firstBank;
    if(previousImage &&
       (previousImage->done != 0 ||
        (previousImage->handoff != RECOVERY_ACK && previousImage->handoff != RECOVERY_RETIRING))) {
        return 1;
    }
    uint32_t stackMarker;
    if((uintptr_t)&stackMarker > config->ramEnd ||
       config->ramEntry + image->capsuleLength + 1024 > (uintptr_t)&stackMarker) {
        return 1;
    }
    const volatile uint8_t* source = (const volatile uint8_t*)image + image->capsuleOffset;
    if(RecoveryCRC(source, image->capsuleLength) != image->capsuleChecksum) {
        return 1;
    }
    volatile uint8_t* ram = (volatile uint8_t*)(uintptr_t)config->ramEntry;
    for(uint32_t i = 0; i < image->capsuleLength; ++i) {
        ram[i] = source[i];
    }
    if(RecoveryCRC(ram, image->capsuleLength) != image->capsuleChecksum) {
        return 1;
    }
    typedef int32_t (*Capsule)(const RecoveryImage*, uint32_t, uint32_t);
    Capsule execute = (Capsule)(uintptr_t)config->ramEntry;
    if(execute(image, (uintptr_t)image, RECOVERY_RESUME)) {
        return 1;
    }
    return execute(image, (uintptr_t)image, RECOVERY_HANDOFF) != 0;
}
