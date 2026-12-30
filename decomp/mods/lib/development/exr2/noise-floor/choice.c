/* NOISE REDUCTION levels below -2. Stock stores the level as
 * FM_UI_INPUT(noise_reduction) (0 = -2). The four levels are extra stock
 * choice keys after the stock keys 0..4; the framework saves the selection
 * and applies stock -2 underneath it. */
#include "x70mod.h"
#include "fm_event.h"
#include "api.h"
#include "ui/record/ui_input_settings.h"
#include "fm_ui_input.h"
#include "../../include/fm_development_noise_floor.h"
#include "../../include/target/fm_noise_floor_port.h"
#include "noise_floor_setting.generated.h"
#include "level.h"
#include "x70_mod_settings.h"
#include "fm_lifetime_drain.h"
#include "x70_menu.h"

#define LEVEL_KEY_LUMA_OFF ((unsigned int)FM_NOISE_EXR2_LUMA_OFF)
#define LEVEL_KEY_OFF ((unsigned int)FM_NOISE_EXR2_OFF)

/* Framework trampoline: stock implementation without recursively entering the
 * registered extra-choice dispatcher. Its verified prologue is library-owned. */
extern void x70_settings_apply_stock(unsigned int, unsigned int);

X70_SHARED volatile unsigned int noise_reduction_enabled, noise_reduction_value;
X70_SHARED unsigned int noise_reduction_status;
/* The levels are withdrawn; nothing is registered unless they were offered. */
X70_SHARED static volatile unsigned int withdrawn;
static int added;

int FM_NoiseFloor_hidden(void) { return withdrawn != 0; }

/* Only stock -2 carries an extra level. Any other stock choice, or a
 * cleared selection, shows and saves no extra row. A hidden feature keeps
 * its level for SHOW. */
static unsigned int remembered(void *unused)
{
    (void)unused;
    return noise_reduction_enabled && FM_UI_INPUT(noise_reduction) == 0 ?
        noise_reduction_value : X70_MOD_VALUE_NONE;
}

static unsigned int current(void *unused)
{ return FM_NoiseFloor_hidden() ? X70_MOD_VALUE_NONE : remembered(unused); }

/* Hidden, the stock preference reads stock -2. */
static unsigned int profile_value(void *unused, unsigned int key)
{
    (void)unused;
    return FM_NoiseFloor_hidden() ? X70_MOD_VALUE_NONE : key;
}

int noise_reduction_level(void)
{
    unsigned int key = current(0);
    if (key < LEVEL_KEY_LUMA_OFF || key > LEVEL_KEY_OFF) return 0;
    return (int)(key - LEVEL_KEY_LUMA_OFF) + 1;
}

extern int ui_apply_record_params_after_avout(void);
/* A menu choice runs on the UI task (1), which publishes the record parameters after it. A restore from
 * SETTINGS.JSN (power-on, an SD card change) runs on the settings task: publish them on the UI task, or
 * stills develop with the stock level the power-on published. */
X70_SHARED static volatile int publish_pending;
static void publish(void)
{
    publish_pending = 0;
    (void)ui_apply_record_params_after_avout();
    x70_callback_returned();
}

static void apply(void *unused, unsigned int key)
{
    (void)unused;
    if (key < LEVEL_KEY_LUMA_OFF || key > LEVEL_KEY_OFF) return;
    x70_settings_apply_stock(NOISE_REDUCTION_SETTING, 0); /* stock -2 underneath */
    noise_reduction_enabled = 1;
    noise_reduction_value = key;
    if ((dispatch_current_task() & 0xffff) == 1 || publish_pending) return;
    publish_pending = 1;
    x70_callback_issued();
    if (x70_menu_post(publish)) { publish_pending = 0; x70_callback_returned(); }
}

static void clear(void *unused, unsigned int key)
{
    (void)unused;
    noise_reduction_enabled = 0;
    noise_reduction_value = key;
}

static int status(void *unused, unsigned int key)
{
    (void)unused; (void)key;
    return ui_setting_availability(NOISE_REDUCTION_SETTING, 0);
}

static const char *const level_names[] = {"luma_off", "color_low", "speckle", "off"};
X70_STOCK_CHOICE(nr_levels, NOISE_REDUCTION_SETTING, LEVEL_KEY_LUMA_OFF, "noise_reduction", level_names,
    .current=current, .apply=apply, .clear=clear, .status=status, .remembered=remembered,
    .profile_value=profile_value);

static void init(void)
{
    if (added) noise_reduction_status = nr_levels_register();
}
FM_ON(FM_BootScreenOn, init);

void FM_Development_offerNoiseFloor(bool offered)
{
    withdrawn = !offered;
    if (added) FM_NoiseFloor_showRows();
    added = 1;
}
