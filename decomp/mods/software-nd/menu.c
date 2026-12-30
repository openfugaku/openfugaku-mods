/* The choice of strength: one action and its row on every camera. */
#include "fm_burst_stack.h"
#include "fm_control_hold.h"
#include "fm_drive_offer.h"
#include "fm_event.h"
#include "fm_input.h"
#include "fm_shooting_requests.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "fm_drive_mode_records.h"
#include "arming.h"
#include "context.h"
#include "control.h"
#include "sequence.h"
#include "strength.h"

/* Where SOFTWARE ND is a drive mode of its own, another drive is its OFF. */
#if defined(FM_DRIVE_MODE_RECORDS)
#define FIRST_CHOICE 1
#define CHOICES 5
#define SOFTWARE_ND_ASSIGNED FM_ASSIGN_CONTROL
#else
#define FIRST_CHOICE 0
#define CHOICES 6
#define SOFTWARE_ND_ASSIGNED FM_ASSIGN_Q | FM_ASSIGN_FN | FM_ASSIGN_CONTROL
#endif
FM_FEATURE("SOFTWARE ND");
_Static_assert(CHOICES == SOFTWARE_ND_CHOICES - FIRST_CHOICE, "choices");
const char *const software_nd_choice_labels[CHOICES] = {
#if !FIRST_CHOICE
    "OFF",
#endif
    "AUTO", "ND2", "ND4", "ND8", "ND16"};
const char *const software_nd_choice_names[CHOICES] = {
#if !FIRST_CHOICE
    "off",
#endif
    "auto", "nd2", "nd4", "nd8", "nd16"};

int software_nd_menu_status;

static int read_choice(uint32_t item) { (void)item; return (int)software_nd_choice(); }
static enum FM_Result write_choice(uint32_t item, int choice)
{
    (void)item;
    if (choice < FIRST_CHOICE || choice >= SOFTWARE_ND_CHOICES || software_nd_control_closing()) return FM_Result_REJECTED;
    software_nd_menu_status = software_nd_choose((unsigned int)choice);
    return software_nd_menu_status ? FM_Result_REJECTED : FM_Result_DONE;
}
static int choice_count(uint32_t item) { (void)item; return CHOICES; }
static void choice_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    const int valid = index >= 0 && index < CHOICES;
    const char *caption = valid ? software_nd_choice_labels[index] : "";
    unsigned int i = 0;
    (void)item;
    out->key = valid ? (uint32_t)(index + FIRST_CHOICE) : FM_ACTION_NONE;
    out->allowed = valid && !software_nd_control_closing();
    while (caption[i] && i + 1 < sizeof out->caption.utf8) {
        out->caption.utf8[i] = caption[i];
        ++i;
    }
    out->caption.utf8[i] = 0;
}
FM_ACTION(software_nd, .label = "SOFTWARE ND",
          .read = read_choice, .write = write_choice,
          .count = choice_count, .option = choice_option,
          .option_names = software_nd_choice_names, .option_limit = CHOICES,
          .assign = SOFTWARE_ND_ASSIGNED);

#if defined(FM_DRIVE_MODE_RECORDS)
FM_DRIVE_MODE_VALUE_RECORD(software_nd_strength_item, 0x12, "SOFTWARE ND", software_nd, CHOICES);
#else
extern struct software_nd_context software_nd_context;
extern struct software_nd_arming software_nd_arming;
extern struct software_nd_sequence software_nd_sequence;
enum FM_MenuStatus SoftwareND_menuStatus(void)
{
    return FM_FEATURE_HIDDEN() || !FM_BurstStack_supported() ? FM_MenuStatus_HIDDEN : FM_MenuStatus_ENABLED;
}
FM_MENU(software_nd, VALUE(software_nd, STATUS(SoftwareND_menuStatus)));
FM_MENU_ATTACH(software_nd, AFTER(shooting.interval_timer_shooting));

static unsigned int held,right_down;
static int picker_ready(void)
{
    /* DRIVE can own the selector without activating the stock menu cursor.
     * Leave its keys alone until the shooting context has resumed. */
    return software_nd_context.phase==ND_CONTEXT_IDLE &&
        !(FM_ShootingRequests_state() & (FM_ShootingState_NOT_SHOOTING | FM_ShootingState_MENU)) &&
        software_nd_arming.phase==ND_ARM_IDLE &&
        (software_nd_sequence.phase==ND_SEQUENCE_IDLE || software_nd_sequence.phase==ND_SEQUENCE_COMPLETE);
}
/* An assigned button: a tap switches between OFF and the last strength, a
 * hold opens the strengths. */
static void press(enum x70_trigger_phase phase,unsigned int key)
{
    (void)key;
    if(phase==X70_TRIGGER_PRESS)held=0;
    else if(phase==X70_TRIGGER_HOLD) {
        held=1;
        if(picker_ready())software_nd_menu_status=FM_DriveOffer_openPicker();
    } else if(phase==X70_TRIGGER_RELEASE && !held)
        software_nd_menu_status=software_nd_control_choose(
            software_nd_control.selected ? 0 : software_nd_control.strength+1);
    else if(phase==X70_TRIGGER_CANCEL)held=1;
}
static struct FM_ControlHold button={.action="software_nd",.phase=press};
/* RIGHT opens the strengths while ND is selected. */
static int right(unsigned int code,unsigned int operation,unsigned int phase)
{
    (void)operation;
    if(code!=5)return 0;
    if(right_down) {if(phase==FM_INPUT_KEY_RELEASE)right_down=0;return 1;}
    if(phase || !software_nd_control.selected || !picker_ready())return 0;
    /* RIGHT is an open mod menu's key (Focalized UI). */
    if(FM_ShootingRequests_state() & FM_ShootingState_MOD_MENU)return 0;
    right_down=1;
    software_nd_menu_status=FM_DriveOffer_openPicker();
    return 1;
}
static void initialize(void)
{
    FM_ControlHold_register(&button);
    software_nd_menu_status=FM_Input_keyFilterRegister(right);
}
FM_ON(FM_BootBackground, initialize);
#endif
