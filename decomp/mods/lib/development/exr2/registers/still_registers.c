/* The eleven still-engine copy sites: ten group writers at +0x14 and the LMO
 * bank at hw_image_prepare_c6ec_registers+0x40 (the second BL image_registers_read,
 * verified 0x93bd34 = eb00fa83). The first BL of that function (+0x2c, 0x93bd20)
 * copies a one-word stack-disable source and stays stock. */
#include "api.h"
#include "x70mod.h"
#include "fm_still_registers.h"
#include "imaging/engine/image_engine_state.h"

void hw_image_prepare_c6ec_registers(unsigned int register_base);
extern const unsigned char hw_image_c50c_copies[], hw_image_extended_config_copies[], hw_image_c5cc_copies[],
    hw_image_matrix_copies[], hw_image_c614_copies[], hw_image_aux_config_copies[], hw_image_config_copies[],
    hw_image_c6a4_copies[], hw_image_c848_copies[], hw_image_c5a8_copies[], hw_image_c6ec_copies[];

void image_registers_read(unsigned int base, const struct ImageRegisterCopy *copies, int count);

X70_SHARED static struct still_register_filter_state *filters;

int FM_Development_addRegisterFilter(const struct still_register_filter *filter, struct still_register_filter_state *state)
{
    return FM_Development_insertFilter(&filters, filter, state);
}

static int still_register_table(const void *copies)
{
    const void *tables[STILL_REGISTER_TABLE_COUNT] = {
        hw_image_c50c_copies, hw_image_extended_config_copies, hw_image_c5cc_copies, hw_image_matrix_copies,
        hw_image_c614_copies, hw_image_aux_config_copies, hw_image_config_copies, hw_image_c6a4_copies,
        hw_image_c848_copies, hw_image_c5a8_copies, hw_image_c6ec_copies};
    int i;
    for (i = 0; i < STILL_REGISTER_TABLE_COUNT; i++)
        if (tables[i] == copies)
            return i;
    return STILL_REGISTER_TABLE_UNKNOWN;
}

void still_registers_copy(unsigned int base, const struct ImageRegisterCopy *copies, int count)
{
    int table = still_register_table(copies), filtered, i;
    filtered = FM_Development_beginCopy(filters, table, (void *)base);
    if (!filtered) {
        image_registers_read(base, copies, count);
    } else {
        for (i = 0; i < count; ++i) {
            const unsigned int *source = (const unsigned int *)(base + copies[i].offset);
            volatile unsigned int *destination = copies[i].buffer;
            unsigned int j, n = copies[i].count, value;
            for (j = 0; j < n; ++j) {
                value = source[j];
                value = FM_Development_filterWord(filters, &destination[j], value);
                destination[j] = value;
            }
        }
    }
    FM_Development_endCopy(filters, table, (void *)base);
}

FM_HOOK_BL((unsigned int)&hw_image_c50c_read_registers + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_extended_config_read_shadow + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_c5cc_read_registers + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_matrix_read_shadow + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_c614_read_registers + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_aux_config_read_shadow + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_config_read_shadow + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_c6a4_read_registers + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_c848_read_registers + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_c5a8_read_registers + 0x14, still_registers_copy);
FM_HOOK_BL((unsigned int)&hw_image_prepare_c6ec_registers + 0x40, still_registers_copy);
