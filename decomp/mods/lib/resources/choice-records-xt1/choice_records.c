/* XT1 5.52 ordinary-choice record builder; this ABI is not X70's. */
#include "xt1_choice_records.h"
#include "fm_word_access.h"

#include <stdint.h>

int xt1_choice_records_write(void *destination, size_t capacity_bytes,
                             const uint32_t *label_resources,
                             size_t label_count)
{
    unsigned char *bytes = (unsigned char *)destination;
    size_t required_bytes;
    size_t index;

    if (label_count == 0u) return 1;
    if (!destination || !label_resources ||
        label_count > SIZE_MAX / XT1_CHOICE_RECORD_BYTES)
        return 0;

    required_bytes = label_count * XT1_CHOICE_RECORD_BYTES;
    if (required_bytes > capacity_bytes) return 0;

    for (index = 0; index < label_count; ++index) {
        unsigned char *record = bytes + index * XT1_CHOICE_RECORD_BYTES;
        size_t byte_index;

        for (byte_index = 0; byte_index < XT1_CHOICE_RECORD_BYTES;
             ++byte_index)
            record[byte_index] = 0;
        FM_writeLe32(record + XT1_CHOICE_LABEL_WORD * 4u,
                     label_resources[index]);
    }

    return 1;
}
