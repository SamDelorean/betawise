#include "Recovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    assert(sizeof(RecoveryImage) == 216 && sizeof(RecoveryStep) == 28 &&
           sizeof(RecoveryCatalog) == 16);
    assert(offsetof(RecoveryImage, previousStartup) == RECOVERY_BOOT_PREFIX_BYTES);
    assert(RecoveryCRC("123456789", 9) == 0xcbf43926u);
    assert(RecoveryCRC("", 0) == 0);

    struct {
        RecoveryImage image;
        RecoveryStep step;
        RecoveryPart part;
        RecoveryCatalog catalog;
    } record;

    memset(&record, 0, sizeof record);
    record.image.bytes = sizeof record;
    record.image.stepOffset = sizeof(RecoveryImage);
    record.image.partOffset = sizeof(RecoveryImage) + sizeof(RecoveryStep);
    record.image.catalogOffset = record.image.partOffset + sizeof(RecoveryPart);
    record.image.stepCount = record.image.partCount = record.image.catalogCount = 1;
    uint32_t original = RecoveryImageCRC(&record.image);
    record.image.checksum = 0x12345678;
    record.image.commit = RECOVERY_COMMIT;
    record.image.done = 0x0000ffff;
    record.image.handoff = 0;
    record.image.planChecksum = 0xabcdef01;
    record.step.prepared = 0x00ffffff;
    record.step.applied = 0;
    assert(RecoveryImageCRC(&record.image) == original);
    uint32_t envelope = RecoveryEnvelopeCRC(&record.image);
    record.catalog.id = 1;
    assert(RecoveryImageCRC(&record.image) != original);
    assert(RecoveryEnvelopeCRC(&record.image) == envelope);
    record.catalog.id = 0;
    record.part.source = 1;
    assert(RecoveryImageCRC(&record.image) != original);
    puts("PASS CRC-32 vectors, wire sizes, mutable exclusions, catalog/source coverage");
}
