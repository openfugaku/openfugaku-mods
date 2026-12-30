/* One registered value, and a mailbox that runs the stock custom-setting
 * operations on the UI task so a test can drive them without the menus.
 * Host: write fixture_slot (and fixture_live) and fixture_command, then press
 * any button; fixture_done counts finished commands. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "fm_input.h"
#include "fm_custom_extra.h"

extern void custom_setting_save(void);
extern void custom_setting_recall(unsigned int slot);
extern void custom_setting_edit_load(void);
extern void custom_setting_reset_edit(void);
extern void setp_apply_row(unsigned int property, unsigned int row);
extern volatile unsigned char custom_setting_slot;

enum { SAVE = 1, RECALL, EDIT_LOAD, DEFAULTS, FILM };
volatile int fixture_live;
volatile unsigned int fixture_command, fixture_slot, fixture_done;

static int live_get(void) { return fixture_live; }
static void live_set(int value) { fixture_live = value; }
static const struct FM_CustomExtra fixture_value = {"fixture_value", 7, live_get, live_set};
FM_CUSTOM_EXTRA_ENROLL(fixture_value);

/* A key press in REC runs the pending command on the UI task and is consumed. */
static int key_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    unsigned int command = fixture_command, slot = fixture_slot;
    (void)code; (void)operation;
    if (phase != X70_MENU_KEY_PRESS || !command) return 0;
    if (command == SAVE) { custom_setting_slot = (unsigned char)slot; custom_setting_save(); }
    else if (command == RECALL) custom_setting_recall(slot);
    else if (command == EDIT_LOAD) { custom_setting_slot = (unsigned char)slot; custom_setting_edit_load(); }
    else if (command == DEFAULTS) { custom_setting_slot = (unsigned char)slot; custom_setting_reset_edit(); }
    else if (command == FILM) setp_apply_row(0x2fc, slot);
    fixture_command = 0;
    ++fixture_done;
    return 1;
}

static void boot(void) { (void)FM_Input_keyFilterRegister(key_filter); }
FM_ON(FM_BootScreenOn, boot);
