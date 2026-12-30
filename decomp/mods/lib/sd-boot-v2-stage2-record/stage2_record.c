/* Stage-2 boot record helpers; no stock services or heap. */
#include "x70_ota_stage2.h"

static int same(const char *left, const char *right)
{
    unsigned int index;
    for (index = 0; index < FM_STAGE2_RECORD_FIRMWARE; ++index) {
        if (left[index] != right[index]) return 0;
        if (!right[index]) return 1;
    }
    return 1;
}

unsigned int fm_stage2_record_check(const struct fm_stage2_boot_record *record)
{
    unsigned int value = 2166136261u;
    unsigned int index;
    if (!record) return 0;
    value = (value ^ record->magic) * 16777619u;
    value = (value ^ record->version) * 16777619u;
    value = (value ^ record->size) * 16777619u;
    value = (value ^ record->gen) * 16777619u;
    value = (value ^ record->slot) * 16777619u;
    value = (value ^ record->chained) * 16777619u;
    for (index = 0; index < FM_STAGE2_RECORD_FIRMWARE; ++index)
        value = (value ^ (unsigned char)record->firmware[index]) * 16777619u;
    return value;
}

void fm_stage2_record_clear(volatile struct fm_stage2_boot_record *record)
{
    unsigned int index;
    if (!record) return;
    record->magic = 0;
    record->version = 0;
    record->size = 0;
    record->gen = 0;
    record->slot = 0;
    record->chained = 0;
    for (index = 0; index < FM_STAGE2_RECORD_FIRMWARE; ++index)
        record->firmware[index] = 0;
    record->check = 0;
}

void fm_stage2_record_publish(volatile struct fm_stage2_boot_record *record,
                              const char *firmware, unsigned int gen,
                              unsigned int slot, unsigned int chained)
{
    unsigned int index;
    if (!record) return;
    for (index = 0; index < FM_STAGE2_RECORD_FIRMWARE; ++index) {
        char value = firmware && firmware[index] && index + 1 < FM_STAGE2_RECORD_FIRMWARE
            ? firmware[index] : 0;
        record->firmware[index] = value;
    }
    record->magic = FM_STAGE2_RECORD_MAGIC;
    record->version = FM_STAGE2_RECORD_VERSION;
    record->size = sizeof *record;
    record->gen = gen;
    record->slot = slot;
    record->chained = chained ? 1u : 0u;
    record->check = fm_stage2_record_check((const struct fm_stage2_boot_record *)record);
}

int fm_stage2_record_valid(const struct fm_stage2_boot_record *record,
                           const char *firmware)
{
    if (!record || !firmware) return 0;
    if (record->magic != FM_STAGE2_RECORD_MAGIC) return 0;
    if (record->version != FM_STAGE2_RECORD_VERSION) return 0;
    if (record->size != sizeof *record) return 0;
    if (record->slot > 1u) return 0;
    if (record->chained > 1u) return 0;
    if (!same(record->firmware, firmware)) return 0;
    return record->check == fm_stage2_record_check(record);
}
