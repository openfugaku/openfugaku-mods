#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "ui/record/ui_input_settings.h"
#include "film_preference.generated.h"
extern struct shared_ui_input_settings ui_input_settings;
extern volatile unsigned int film_builtin_enabled,film_cards_enabled;
/* Keep every extended selection outside the native four-bit profile fields.
 * The shared framework owns persistence, preview rollback and custom scope. */
struct film_selection { unsigned int setting; int bracket; unsigned int key; };
X70_SHARED static struct film_selection selections[]={
    {FILM_PREFERENCE_SETTING,-1,X70_MOD_VALUE_NONE},
    {FILM_PREFERENCE_BKT1_SETTING,0,X70_MOD_VALUE_NONE},
    {FILM_PREFERENCE_BKT2_SETTING,1,X70_MOD_VALUE_NONE},
    {FILM_PREFERENCE_BKT3_SETTING,2,X70_MOD_VALUE_NONE}
};
X70_SHARED unsigned int film_preference_status;
static unsigned int current(void *context)
{ return ((struct film_selection *)context)->key; }
static unsigned int profile_value(void *context,unsigned int key)
{ (void)context; return key<FILM_PREFERENCE_CARD_KEY_FIRST ? key : FILM_PREFERENCE_CARD_ID_FIRST+key-FILM_PREFERENCE_CARD_KEY_FIRST; }
extern int ui_apply_record_params_after_avout(void);
static void publish(void)
{
    (void)ui_apply_record_params_after_avout();
    x70_callback_returned();
}
static void apply(void *context,unsigned int key)
{
    struct film_selection *selection=context;
    if (key<FILM_PREFERENCE_CARD_KEY_FIRST ? !film_builtin_enabled : !film_cards_enabled) return;
    selection->key=key;
    if (selection->bracket<0) ui_apply_available_fsim(ui_input_settings.record_mode);
    else ui_input_set_film_simulation_bracket(profile_value(context,key),selection->bracket);
    /* A menu choice runs on the UI task (1), which publishes the record parameters after it. A restore from
     * SETTINGS.JSN (power-on, an SD card change) runs on the settings task: publish them on the UI task, or
     * stills keep the film the power-on published (X-E2S kits 127 and 129). */
    if ((dispatch_current_task()&0xffff)==1) return;
    x70_callback_issued();
    if (x70_menu_post(publish)) x70_callback_returned();
}
static void clear(void *context,unsigned int key)
{ (void)key; ((struct film_selection *)context)->key=X70_MOD_VALUE_NONE; }
extern int x70_settings_availability_stock(unsigned int setting,unsigned int key);
static int status(void *context,unsigned int key)
{
    struct film_selection *selection=context;
    /* Card keys stay stock's to answer even without card-films: stock asks
     * this setting about the first card key (0x18 on the X-E2S) for the FILM
     * SIMULATION row itself, and 3 there hid the row. apply() still refuses
     * them while cards are not registered. */
    if (key<FILM_PREFERENCE_CARD_KEY_FIRST && !film_builtin_enabled) return 3;
    return x70_settings_availability_stock(selection->setting,key);
}
static const char *const names[]={
    "eterna","classic_negative","bleach_bypass","nostalgic_negative","reala_ace",
    "neutral","acros","acros_yellow","acros_red","acros_green",
    "card_200","card_201","card_202","card_203","card_204","card_205","card_206","card_207",
    "card_208","card_209","card_210","card_211","card_212","card_213","card_214","card_215"
};
#define PREFERENCE(owner,index,field,key) X70_STOCK_CHOICE(owner,field,FILM_PREFERENCE_FIRST,key,names, \
    .context=&selections[index],.current=current,.apply=apply,.clear=clear,.status=status,.profile_value=profile_value)
PREFERENCE(film_preference,0,FILM_PREFERENCE_SETTING,"film_simulation");
PREFERENCE(film_bracket_1_preference,1,FILM_PREFERENCE_BKT1_SETTING,"film_bracket_1");
PREFERENCE(film_bracket_2_preference,2,FILM_PREFERENCE_BKT2_SETTING,"film_bracket_2");
PREFERENCE(film_bracket_3_preference,3,FILM_PREFERENCE_BKT3_SETTING,"film_bracket_3");
static void initialize(void)
{
    film_preference_status=film_preference_register();
    film_preference_status|=film_bracket_1_preference_register();
    film_preference_status|=film_bracket_2_preference_register();
    film_preference_status|=film_bracket_3_preference_register();
}
FM_ON(FM_BootScreenOn, initialize);
