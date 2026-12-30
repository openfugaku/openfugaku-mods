#include "xt1_settings_rows.h"
#include "xt1_choice_records.h"
#include "x70_mod_settings.h"
#include "fm_word_access.h"
#include <limits.h>

int xt1_setting_choice_rows(unsigned int id, uint32_t *children,
                            unsigned int capacity, void *records,
                            size_t record_bytes)
{
    struct x70_mod_setting_choice_view view;
    struct x70_mod_setting_choice_row row;
    unsigned char *destination = records;
    size_t count, needed;
    unsigned int index;

    if (!children || !records || (size_t)capacity > SIZE_MAX / (2u * sizeof(uint32_t)))
        return -1;
    if (x70_mod_setting_choice_view_open(id, capacity, &view) < 0)
        return -1;
    if (view.count > INT_MAX)
        return -1;
    count = view.count ? view.count : 1u;
    if (count > SIZE_MAX / XT1_CHOICE_RECORD_BYTES)
        return -1;
    needed = count * XT1_CHOICE_RECORD_BYTES;
    if (record_bytes < needed)
        return -1;

    for (index = 0; index < view.count; ++index) {
        uint32_t label, value;
        unsigned char *record = destination + (size_t)index * XT1_CHOICE_RECORD_BYTES;
        if (x70_mod_setting_choice_view_row(&view, index, &row) < 0)
            return -1;
        label = row.resource;
        value = x70_mod_setting_choice_view_value_resource(&view, &row);
        children[2u * (size_t)index] = row.key;
        children[2u * (size_t)index + 1u] = 0;
        if (!xt1_choice_records_write(record, XT1_CHOICE_RECORD_BYTES, &label, 1))
            return -1;
        /* The ordinary parent-row renderer uses word 0 as the value resource. */
        FM_writeLe32(record, value);
    }
    if (!view.count) {
        uint32_t label = 0;
        if (!xt1_choice_records_write(destination, XT1_CHOICE_RECORD_BYTES, &label, 1))
            return -1;
    }
    children[2u * (size_t)view.count] = X70_MOD_VALUE_NONE;
    children[2u * (size_t)view.count + 1u] = 0;
    return (int)view.count;
}
