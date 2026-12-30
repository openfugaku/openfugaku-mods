/* A declared extension of stock NR, which belongs to custom settings. */
#include "fm_event.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "x70_settings.h"
extern struct x70_settings_file x70_stock_choice_settings;
X70_SHARED unsigned int stock_choice_fixture_value=X70_MOD_VALUE_NONE;
X70_SHARED unsigned int stock_choice_fixture_status;
X70_SHARED unsigned int stock_choice_fixture_hidden;
static unsigned int remembered(void *context)
{ (void)context; return stock_choice_fixture_value; }
static unsigned int current(void *context)
{ return stock_choice_fixture_hidden ? X70_MOD_VALUE_NONE : remembered(context); }
static void apply(void *context,unsigned int key)
{ (void)context; stock_choice_fixture_value=key; }
static void clear(void *context,unsigned int key)
{ (void)context; (void)key; stock_choice_fixture_value=X70_MOD_VALUE_NONE; }
static const char *const names[]={"extended","alternate"};
X70_STOCK_CHOICE(nr_extension,0x175,6,"noise_reduction",names,
    .current=current,.apply=apply,.clear=clear,.remembered=remembered);
extern void *volatile stock_choice_fixture_exports[];
static void initialize(void)
{
    (void)stock_choice_fixture_exports[0];
    stock_choice_fixture_status=nr_extension_register();
}
FM_ON(FM_BootSettings, initialize);
unsigned int stock_choice_fixture_generation(void)
{ return x70_stock_choice_settings.requested; }
unsigned int stock_choice_fixture_saved(void)
{ return x70_stock_choice_settings.completed==x70_stock_choice_settings.requested; }
void stock_choice_fixture_hide(unsigned int hidden)
{ stock_choice_fixture_hidden=hidden; }
X70_SHARED void *volatile stock_choice_fixture_exports[]={stock_choice_fixture_generation,stock_choice_fixture_hide,stock_choice_fixture_saved};

/* Test mailbox. A physical key dispatches stock operations on the UI task. */
extern void ui_frame_set_field_11390(int);
extern unsigned int ui_apply_record_profile_kind(unsigned int);
extern void ui_apply_record_profile_mode(int);
extern int ui_profile_setting_write(unsigned int, int, int, int);
volatile unsigned int revision_command, revision_done, revision_value;
volatile unsigned int revision_result;

static int input(unsigned int code, unsigned int action, unsigned int phase)
{
    const unsigned int command = revision_command;
    (void)code;
    (void)action;
    if (phase != FM_INPUT_KEY_PRESS || !command) return 0;
    switch (command) {
    case 1:
        ui_frame_set_field_11390(0);
        revision_result = ui_apply_record_profile_kind(1);
        break;
    case 2:
        ui_profile_setting_write(0x175, revision_value, 0, 7);
        revision_result = ui_apply_record_profile_kind(0x53);
        break;
    case 3:
        ui_apply_record_profile_mode(0);
        break;
    }
    revision_command = 0;
    ++revision_done;
    return 1;
}

static void register_revision_input(void) { (void)FM_Input_keyFilterRegister(input); }
FM_ON(FM_BootScreenOn, register_revision_input);
