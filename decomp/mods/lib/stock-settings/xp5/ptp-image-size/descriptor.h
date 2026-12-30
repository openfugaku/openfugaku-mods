#ifndef FM_PTP_IMAGE_SIZE_DESCRIPTOR_H
#define FM_PTP_IMAGE_SIZE_DESCRIPTOR_H

#include <stddef.h>
#include <stdint.h>

struct fm_ptp_property_record {
    uint32_t property;
    uint32_t datatype;
    uint32_t access;
    uint32_t form;
    unsigned char reserved[0x38];
    uint32_t setting;
};

_Static_assert(sizeof(struct fm_ptp_property_record) == 0x4c, "XP5 PTP descriptor row");
_Static_assert(offsetof(struct fm_ptp_property_record, setting) == 0x48, "XP5 setting field");

/* Only called after the stock descriptor resolver reaches its terminator. */
const struct fm_ptp_property_record *FM_StockSettingsXp5Ptp_missing(uint32_t property);

#endif
