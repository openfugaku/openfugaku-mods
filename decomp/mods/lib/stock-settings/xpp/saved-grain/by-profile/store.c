/* The stored GRAIN EFFECT of the dial positions P, S, A and M, whatever position the dial is at: AUTO and the scene
 * positions work with OFF and keep that value, C1 and up each have a value of their own. */
#include "x70mod.h"
#include "../include/fm_saved_grain_store.h"

extern const unsigned int *const setp_conv_tables[];
unsigned int setp_apply_row(unsigned int property, unsigned int key);
unsigned int setp_get(unsigned int property, unsigned int bank);
#ifdef XPP_BACKUP_GET_COPY_ARGUMENT
#define backup_get backup_get_by_profile
#endif
unsigned int backup_get(unsigned int property, unsigned int bank, unsigned int defaults, unsigned int profile);
unsigned int backup_set_by_profile(unsigned int property, unsigned int stored, unsigned int bank, unsigned int profile);
extern char ui_backup_live_block[];
int ui_backup_read(void *block);
int ui_backup_write(void *block);

/* The first word of a row is the stored value. */
static unsigned int stored_value(unsigned int row)
{
    return setp_conv_tables[XPP_SETP_GRAIN][4 * row];
}

bool FM_SavedGrainStore_holds(unsigned int row)
{
    return backup_get(XPP_SETP_GRAIN, 0, 0, XPP_LIVE_PROFILE) == stored_value(row);
}

/* As stock's setter, which stores for the dial's position only: load the live settings from stock's settings store,
 * change them, save them there. A change that is not saved is gone at stock's next load. */
void FM_SavedGrainStore_set(unsigned int row)
{
    (void)ui_backup_read(ui_backup_live_block);
    if (backup_set_by_profile(XPP_SETP_GRAIN, stored_value(row), 0, XPP_LIVE_PROFILE) != 1)
        return;
    (void)ui_backup_write(ui_backup_live_block);
    if (setp_get(XPP_SETP_GRAIN, 0) == stored_value(row))
        (void)setp_apply_row(XPP_SETP_GRAIN, row);      /* the dial is on that value: use it now */
}
