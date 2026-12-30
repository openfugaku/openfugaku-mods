/* A burst is shot through stock's own settings. This keeps the user's values
 * and puts them back; the feature decides when. */
#include "loan.h"

extern void ui_apply_setting(unsigned int setting, unsigned int key);
extern int ui_setting_get_current_profile_value_forward(int setting, int index);
extern void ui_setting_set_current_profile_value_forward(unsigned int setting, int value, int index);
extern int uicom_map_setting_code(unsigned int setting, int value, int from, int to);
extern void app_copy_bytes(void *to, const void *from, unsigned int size);

enum lent_setting { QUALITY, RAW, RATE, SHUTTER, DRIVE, LENT };
struct FM_BurstLoan FM_BurstSettings_loan;

/* Each setting, its byte in the bank stock saves (the settings bank from 0x10
 * on) and the value the loan stores. IMAGE QUALITY keeps its RAW part in 0x1b. */
static const struct { unsigned short setting, saved, lent; } settings[LENT] = {
    [QUALITY] = {SETTING_QUALITY, 0xd3 - 0x10, 0}, [RAW] = {0x1b, 0x33 - 0x10, 0},
    [RATE] = {SETTING_RATE, 0x1ae - 0x10, 7}, [SHUTTER] = {SETTING_SHUTTER_TYPE, 0x1c1 - 0x10, 1},
    [DRIVE] = {SETTING_DRIVE, 0x106 - 0x10, 1},
};

static unsigned int stored(unsigned int i)
{ return (unsigned int)ui_setting_get_current_profile_value_forward(settings[i].setting, 0); }
static void store(unsigned int i)
{ ui_setting_set_current_profile_value_forward(settings[i].setting, (int)FM_BurstSettings_loan.user[i], 0); }

/* The settings that still hold the loan's value. Any other value is the
 * user's own later choice. Quality and its RAW part count as one setting. */
static unsigned int lent(const unsigned char *image)
{
    unsigned int i, mask = 0;
    if (!FM_BurstSettings_loan.valid) return 0;
    for (i = 0; i < LENT; i++)
        if ((image ? image[settings[i].saved] : stored(i)) == settings[i].lent) mask |= 1u << i;
    return (mask & 3) == 3 ? mask : mask & ~3u;
}

int FM_BurstSettings_note(void)
{
    unsigned int i, mask = lent(0);
    for (i = 0; i < LENT; i++) if (!(mask >> i & 1)) FM_BurstSettings_loan.user[i] = stored(i);
    return (int)(mask >> DRIVE & 1);
}

bool FM_BurstSettings_supported(void) { return true; }
bool FM_BurstSettings_lent(void) { return FM_BurstSettings_loan.valid != 0; }

/* Stock compares this image with the last saved one and writes it to flash
 * when they differ, at POWER off for example. With the user's values in it, a
 * start without FujiMod has them and the next start with it borrows from them
 * again. The live settings stay lent, so stock can save and keep running. */
void FM_BurstSettings_save(void *image, const void *bank, unsigned int size)
{
    unsigned char *bytes = image;
    unsigned int i, mask;
    app_copy_bytes(image, bank, size);
    mask = lent(bytes);
    for (i = 0; i < LENT; i++)
        if (mask >> i & 1) bytes[settings[i].saved] = (unsigned char)FM_BurstSettings_loan.user[i];
}
void FM_BurstSettings_driveChosen(const void *context, unsigned int key) { (void)context; (void)key; }

/* Apply the user's values to the camera, then store them exactly. Stock can
 * hold a live value back, such as RAW in ADVANCED FILTER. */
void FM_BurstSettings_giveBack(FM_BurstSettingsApply apply, const void *context, unsigned int key)
{
    static const unsigned char order[] = {RATE, SHUTTER, QUALITY};
    const int chosen = apply == FM_BurstSettings_driveChosen;
    unsigned int i, mask = lent(0);
    /* CONTINUOUS chosen in stock's DRIVE menu includes its rate. After any
     * other row only store the rate: applying it selects CONTINUOUS again. */
    if (chosen && mask >> DRIVE & 1) mask &= ~(1u << RATE);
    if (apply) mask &= ~(1u << DRIVE);
    for (i = (unsigned int)chosen; i < sizeof order; i++) if (mask >> order[i] & 1)
        ui_apply_setting(settings[order[i]].setting, (unsigned int)uicom_map_setting_code(
            settings[order[i]].setting, (int)FM_BurstSettings_loan.user[order[i]], 1, 0));
    if (apply) apply(context, key);
    else if (mask >> DRIVE & 1) {
        if (FM_BurstSettings_loan.leaf != SETTING_ADVANCED)
            ui_setting_set_current_profile_value_forward(SETTING_ADVANCED, (int)FM_BurstSettings_loan.advanced, 0);
        ui_apply_setting(SETTING_DRIVE, FM_BurstSettings_loan.drive);
        ui_apply_setting(FM_BurstSettings_loan.leaf, FM_BurstSettings_loan.key);
    }
    for (i = 0; i < LENT; i++) if (mask >> i & 1) store(i);
    FM_BurstSettings_loan.valid = 0;
}
