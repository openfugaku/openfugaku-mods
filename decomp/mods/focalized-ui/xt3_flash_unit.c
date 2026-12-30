#include "fm_hook.h"

/* Stock's flash unit state setter (flash_unit_state_set) stores the byte at +0x24 of the flash unit
 * record, which the Q screen's flash tiles' readers test; a flash switched on or off changes it
 * without a setparam of ours. Each change bumps the count, and the Q screen re-reads every tile when
 * it moved. Selected per body (xp4_targets): a body without the symbol does not link this file. */
extern const unsigned char *flash_unit_record;
static volatile unsigned int flash_unit_changes;

unsigned int Focalized_xt3FlashUnitChanges(void);
unsigned int Focalized_xt3FlashUnitChanges(void)
{
    return flash_unit_changes;
}

int xt3_q_flash_unit_hook(unsigned int *args);
int xt3_q_flash_unit_hook(unsigned int *args)
{
    if (flash_unit_record && flash_unit_record[0x24] != (unsigned char)args[0]) ++flash_unit_changes;
    return 0;
}
FM_HOOK_ENTRY_ARGS(flash_unit_state_set, xt3_q_flash_unit_hook);
