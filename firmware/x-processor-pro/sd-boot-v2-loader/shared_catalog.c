#include "shared_loader.h"
#include "shared_catalog.generated.h"

static uint32_t crc32_bytes(const uint8_t *bytes, uint32_t length)
{
    uint32_t value = 0xffffffffu;
    while (length--) {
        uint32_t bit;
        value ^= *bytes++;
        for (bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ (0xedb88320u & (0u - (value & 1u)));
    }
    return value ^ 0xffffffffu;
}

int v2_record_valid(const struct v2_body_record *record)
{
    if (!record || record->device_selector > 2u || record->magic != V2_RECORD_MAGIC ||
        record->version != V2_RECORD_VERSION ||
        record->record_size != V2_RECORD_SIZE)
        return 0;
    return crc32_bytes((const uint8_t *)record + V2_RECORD_HEADER_SIZE,
                       V2_RECORD_SIZE - V2_RECORD_HEADER_SIZE) == record->crc32;
}

/* Low-RAM entry called by the main loader before it reads the stage-3 file. */
#ifndef TRACE_IO
/* The boot linker places this entry first. Host tests call it by name
 * and their object format may not support ELF section names. */
__attribute__((section(".text.v2_shared_identify_entry"), used))
#endif
const struct v2_body_record *v2_shared_identify_entry(void)
{
    return xpp_shared_identify(v2_catalog, v2_catalog_count);
}
