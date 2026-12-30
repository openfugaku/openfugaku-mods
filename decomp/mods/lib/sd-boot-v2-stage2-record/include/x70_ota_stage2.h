/* Release identity handed from the boot loader to runtime confirmation.
 * Each platform supplies its own address and publication point. */
#ifndef X70_OTA_STAGE2_H
#define X70_OTA_STAGE2_H

#define FM_STAGE2_RECORD_MAGIC 0x53433242u
#define FM_STAGE2_RECORD_VERSION 1u
#define FM_STAGE2_RECORD_FIRMWARE 16
#define FM_STAGE2_RECORD_BYTES 44u

struct fm_stage2_boot_record {
    unsigned int magic;
    unsigned int version;
    unsigned int size;
    unsigned int gen;
    unsigned int slot;
    unsigned int chained;
    char firmware[FM_STAGE2_RECORD_FIRMWARE];
    unsigned int check;
};

typedef char fm_stage2_boot_record_size[
    sizeof(struct fm_stage2_boot_record) == FM_STAGE2_RECORD_BYTES ? 1 : -1];

/* FNV-1a over every field except check itself. */
unsigned int fm_stage2_record_check(const struct fm_stage2_boot_record *record);

/* Clear a record before stage 2 has committed to a release. */
void fm_stage2_record_clear(volatile struct fm_stage2_boot_record *record);

/* Publish a record for gen/slot, with chained nonzero for a FM_EXR2.NEW boot.
 * The firmware string is bounded; a longer name is truncated to 15 bytes. */
void fm_stage2_record_publish(volatile struct fm_stage2_boot_record *record,
                              const char *firmware, unsigned int gen,
                              unsigned int slot, unsigned int chained);

/* 1 when the record is well formed, names this firmware, and slot is A or B. */
int fm_stage2_record_valid(const struct fm_stage2_boot_record *record,
                           const char *firmware);

#endif
