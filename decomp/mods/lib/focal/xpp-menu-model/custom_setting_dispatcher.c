/* focal/xpp-menu-model's stock custom-setting dispatcher: the custom-setting page of
 * the X-T3 shape (custom_setting_command, the target fact of that name). The lib.json
 * "xpp" "target_sources" wiring builds this file on every body that has that
 * dispatcher and custom_setting_none.c on the bodies without it, so xt3_menu_model.c
 * names no firmware.
 *
 * Definitions match include/focal_xt3_menu_model.h. Stock's live name (EDIT CUSTOM NAME)
 * and the bytes stock keeps of it; the setter copies a fixed width, so its source is a
 * zeroed buffer of the widest string (xt3_text_editor.c). */
#include <string.h>

extern int custom_setting_command(unsigned int command);
extern volatile unsigned char custom_setting_slot;
extern int setp_get_string(unsigned int property, char *text, unsigned int length, unsigned int slot);
extern int setp_set_string(unsigned int property, const char *text, unsigned int slot);
extern void setp_get_profile_string(unsigned int property, char *text, unsigned int length,
                                    unsigned int one, unsigned int profile);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in,
                                unsigned int out);
/* lib/custom-setting-extras, when linked. */
extern void FM_CustomExtrasRestoreEditOpening(void) __attribute__((weak));

enum { XT3_CUSTOM_SLOTS = 7, XT3_CUSTOM_OPEN = 1, XT3_CUSTOM_RESTORE = 2,
       XT3_CUSTOM_SAVE_EDIT = 0x5e, XT3_CUSTOM_RESET_EDIT = 0x5d,
       XT3_CUSTOM_NAME_PROPERTY = 0x371, XT3_CUSTOM_NAME_BYTES = 0x19,
       XT3_LIVE_NAME_PROPERTY = 0x371, XT3_LIVE_NAME_BYTES = 0x1a, XT3_STRING_BUFFER = 256 };

/* GET CURRENT I.Q. SETTINGS (Focal's row on a CUSTOM n page): the page shows the slot in the live
 * settings, so "current" is what was live before it: stock's opening snapshot and the extras the
 * open replaced. They fill the page, which stays open for edits; SAVE or SET OK? saves it. */
void Focalized_xt3MenuCustomLoadCurrent(void)
{
    /* The name is the slot's, not the settings': the restore puts back the name of whichever slot
     * the page before loaded (C2's name on C3), so the page's name is kept across it. */
    char name[XT3_STRING_BUFFER];
    memset(name, 0, sizeof name);
    (void)setp_get_string(XT3_LIVE_NAME_PROPERTY, name, XT3_LIVE_NAME_BYTES, 0);
    (void)custom_setting_command(XT3_CUSTOM_RESTORE);
    if (FM_CustomExtrasRestoreEditOpening) FM_CustomExtrasRestoreEditOpening();
    (void)setp_set_string(XT3_LIVE_NAME_PROPERTY, name, 0);
}

int Focalized_xt3MenuCustomEditOpen(unsigned int slot)
{
    if (slot >= XT3_CUSTOM_SLOTS) return 0;
    custom_setting_slot = (unsigned char)slot;
    (void)custom_setting_command(XT3_CUSTOM_OPEN);
    return 1;
}

void Focalized_xt3MenuCustomEditClose(int save)
{
    (void)custom_setting_command(save ? XT3_CUSTOM_SAVE_EDIT : XT3_CUSTOM_RESTORE);
    /* Both leave the live settings as before the page; the extras follow. */
    if (FM_CustomExtrasRestoreEditOpening) FM_CustomExtrasRestoreEditOpening();
}

/* Stock's RESET (custom_setting_reset_edit): the open slot takes its factory defaults, and the live
 * settings go back to before the page; the extras follow both. */
void Focalized_xt3MenuCustomReset(void)
{
    (void)custom_setting_command(XT3_CUSTOM_RESET_EDIT);
    if (FM_CustomExtrasRestoreEditOpening) FM_CustomExtrasRestoreEditOpening();
}

int Focalized_xt3MenuCustomName(unsigned int slot, char *text, unsigned int capacity)
{
    char name[0x28];
    unsigned int i;
    if (slot >= XT3_CUSTOM_SLOTS || capacity < 2u) return 0;
    memset(name, 0, sizeof name);
    setp_get_profile_string(XT3_CUSTOM_NAME_PROPERTY, name, XT3_CUSTOM_NAME_BYTES, 1,
                            conv_lookup(0x2d, slot, 0, 1) & 0xff);
    for (i = 0; i + 1u < capacity && i < XT3_CUSTOM_NAME_BYTES && name[i]; ++i) {
        if ((unsigned char)name[i] < 32u || (unsigned char)name[i] > 126u) break;
        text[i] = name[i];
    }
    text[i] = 0;
    return i != 0;
}
