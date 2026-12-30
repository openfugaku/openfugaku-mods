/* SET UP > FUJIMOD SET-UP in the X100VI look (lib/fujimod-setup-page): the X-T3's own rows, declared
 * and attached to the shared page: MENU STYLE, BOOT SETUP (sd-autostart), DISPLAY/MONITORING
 * (rec-tally) and HIDE FEATURES. A mod's rows read hidden in an image without that mod. While BOOT
 * SETUP's change runs, a notice over the page says not to turn the camera off (MenuModal); with the menu
 * closed the installer's own screen message does. The STOCK look's FUJIMOD SET-UP holds MENU STYLE alone
 * (xt3_menu_screen.c). */
#include "Confirmation.h"
#include "MenuStack.h"
#include "TextKeyboard.h"
#include "fm_action_declare.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_focal_host.h"
#include "menu_modal.h"
#include "xt3_menu_style.h"
#include <string.h>

static const struct FM_ActionChoiceDeclaration xt3_off_on[] = {{"OFF", 0}, {"ON", 1}};

/* ---- MENU STYLE ---------------------------------------------------------- */

static const struct FM_ActionChoiceDeclaration xt3_style_choices[] = {
    {"STOCK", FOCALIZED_XT3_STYLE_STOCK, 0, "stock"},
    {"X100VI", FOCALIZED_XT3_STYLE_X100VI, 0, "x100vi"},
};

static int xt3_style_read(uint32_t item)
{
    (void)item;
    return Focalized_xt3StyleGet();
}

static enum FM_Result xt3_style_write(uint32_t item, int value)
{
    (void)item;
    if (value < 0 || value >= FOCALIZED_XT3_STYLES) return FM_Result_REJECTED;
    Focalized_xt3StyleSet(value);
    return FM_Result_DONE;
}

FM_ACTION(xt3_menu_style, .label = "MENU STYLE", .read = xt3_style_read, .write = xt3_style_write,
          FM_CHOICES(xt3_style_choices));
FM_MENU(xt3_menu_style, VALUE(xt3_menu_style));
FM_MENU_ATTACH(xt3_menu_style, IN(fujimod_setup), ORDER(1));

/* ---- BOOT SETUP (sd-autostart) ------------------------------------------- */

extern volatile int SdAutostart_installedState __attribute__((weak));
extern volatile int SdAutostart_busy __attribute__((weak));
extern volatile int SdAutostart_quiet __attribute__((weak));
extern volatile int SdAutostart_refused __attribute__((weak));
extern const char *SdAutostart_pageText(unsigned int line) __attribute__((weak));
extern int SdAutostart_request(int install, void (*onCompleted)(void)) __attribute__((weak));

/* The change this page asked for while it runs: 0 none, else 1 + install. */
static volatile unsigned char xt3_boot_change;

static const struct FM_ActionChoiceDeclaration xt3_boot_choices[] = {{"MANUAL", 0}, {"AUTOMATIC", 1}};

enum FM_MenuStatus Focalized_xt3BootStatus(void)
{
    return &SdAutostart_installedState && SdAutostart_request ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

/* The installed state (-1 before it is read: no option is current). */
static int xt3_boot_read(uint32_t item)
{
    (void)item;
    return &SdAutostart_installedState ? SdAutostart_installedState : -1;
}

/* The change finished (timer task): the notice goes and the row reads the new state. Or the install
 * was refused and the change is still busy: the notice says so until it finishes. */
static void xt3_boot_completed(void)
{
    if (!(&SdAutostart_busy && SdAutostart_busy)) xt3_boot_change = 0;
    FM_FocalHost_redraw();
}

static enum FM_Result xt3_boot_write(uint32_t item, int value)
{
    (void)item;
    if (!SdAutostart_request || xt3_boot_change) return FM_Result_REJECTED;
    xt3_boot_change = (unsigned char)(1u + (value != 0));
    if (SdAutostart_request(value != 0, xt3_boot_completed) == 0) return FM_Result_DONE;
    xt3_boot_change = 0;
    return FM_Result_REJECTED;
}

static int xt3_boot_enabled(uint32_t item)
{
    (void)item;
    return !xt3_boot_change && !(&SdAutostart_busy && SdAutostart_busy);
}

static int xt3_boot_busy(uint32_t item)
{
    (void)item;
    return xt3_boot_change != 0;
}

FM_ACTION(xt3_boot_setup, .label = "BOOT SETUP", .read = xt3_boot_read, .write = xt3_boot_write,
          .enabled = xt3_boot_enabled, .busy = xt3_boot_busy, .requires_confirmation = true,
          FM_CHOICES(xt3_boot_choices));
FM_MENU(xt3_boot_setup, VALUE(xt3_boot_setup, STATUS(Focalized_xt3BootStatus)));
FM_MENU_ATTACH(xt3_boot_setup, IN(fujimod_setup), ORDER(2));

/* The menu opened or closed (the shutter and PLAYBACK close it): the installer's own screen message takes over from the
 * notice while the menu is closed. */
void Focalized_xt3SetupMenuShown(int shown)
{
    if (xt3_boot_change && &SdAutostart_quiet) SdAutostart_quiet = shown;
}

/* The notice over the page while the change runs. No key puts it away until the change is finished or refused: a camera
 * that is turned off during a flash write may not start again. */
int Focalized_menuModalDialog(struct Focal_Confirmation *out, unsigned int *focus)
{
    const unsigned int change = xt3_boot_change;
    const char *first, *second;
    if (!change) return FOCALIZED_PAGE_DIALOG_NONE;
    if (focus) *focus = 0;
    if (!out) return FOCALIZED_PAGE_DIALOG_NOTICE;
    memset(out, 0, sizeof *out);
    Focal_textSet(&out->title.label, "BOOT SETUP");
    first = SdAutostart_pageText ? SdAutostart_pageText(0) : 0;
    second = first ? SdAutostart_pageText(1) : 0;
    Focal_textSet(&out->lines[0], first ? first : change == 2u ? "INSTALLING AUTOSTART" : "REMOVING AUTOSTART");
    Focal_textSet(&out->lines[1], second ? second : "DO NOT TURN OFF THE CAMERA");
    out->line_count = 2;
    out->stays = !(&SdAutostart_refused && SdAutostart_refused);
    Focal_textSet(&out->accept, out->stays ? "PLEASE WAIT" : "OK");
    return FOCALIZED_PAGE_DIALOG_NOTICE;
}

void Focalized_menuModalAnswer(unsigned int answer)
{
    (void)answer;
}

/* The X-T3's FUJIMOD SET-UP opens no keyboard over the menu. */
int Focalized_menuModalKeyboard(struct Focal_Keyboard *out)
{
    (void)out;
    return 0;
}
const struct Focal_KeyboardDelegate Focalized_menuModalKeyboardDelegate = {0};

/* ---- DISPLAY/MONITORING (rec-tally) -------------------------------------- */

extern int FM_RecTally_enabled(void) __attribute__((weak));
extern void FM_RecTally_setEnabled(int enabled) __attribute__((weak));
extern unsigned int FM_RecTally_thickness(void) __attribute__((weak));
extern void FM_RecTally_setThickness(unsigned int thickness) __attribute__((weak));
extern int FM_RecTally_blink(void) __attribute__((weak));
extern void FM_RecTally_setBlink(int blink) __attribute__((weak));
extern unsigned int FM_RecTally_target(void) __attribute__((weak));
extern void FM_RecTally_setTarget(unsigned int target) __attribute__((weak));

enum FM_MenuStatus Focalized_xt3TallyStatus(void)
{
    return FM_RecTally_enabled && FM_RecTally_setEnabled ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

static int xt3_tally_read(uint32_t item)
{
    (void)item;
    return FM_RecTally_enabled ? FM_RecTally_enabled() != 0 : 0;
}

static enum FM_Result xt3_tally_write(uint32_t item, int value)
{
    (void)item;
    if (!FM_RecTally_setEnabled) return FM_Result_REJECTED;
    FM_RecTally_setEnabled(value != 0);
    return FM_Result_DONE;
}

static const struct FM_ActionChoiceDeclaration xt3_thickness_choices[] = {{"THIN", 0}, {"MEDIUM", 1}, {"THICK", 2}};

static int xt3_thickness_read(uint32_t item)
{
    (void)item;
    return FM_RecTally_thickness ? (int)FM_RecTally_thickness() : 1;
}

static enum FM_Result xt3_thickness_write(uint32_t item, int value)
{
    (void)item;
    if (!FM_RecTally_setThickness || value < 0 || value > 2) return FM_Result_REJECTED;
    FM_RecTally_setThickness((unsigned int)value);
    return FM_Result_DONE;
}

static int xt3_blink_read(uint32_t item)
{
    (void)item;
    return FM_RecTally_blink ? FM_RecTally_blink() != 0 : 0;
}

static enum FM_Result xt3_blink_write(uint32_t item, int value)
{
    (void)item;
    if (!FM_RecTally_setBlink) return FM_Result_REJECTED;
    FM_RecTally_setBlink(value != 0);
    return FM_Result_DONE;
}

static const struct FM_ActionChoiceDeclaration xt3_target_choices[] = {{"BOTH", 0}, {"LCD", 1}, {"EVF", 2}};

static int xt3_target_read(uint32_t item)
{
    (void)item;
    return FM_RecTally_target ? (int)FM_RecTally_target() : 0;
}

static enum FM_Result xt3_target_write(uint32_t item, int value)
{
    (void)item;
    if (!FM_RecTally_setTarget || value < 0 || value > 2) return FM_Result_REJECTED;
    FM_RecTally_setTarget((unsigned int)value);
    return FM_Result_DONE;
}

FM_ACTION(xt3_tally_frame, .label = "REC TALLY FRAME", .read = xt3_tally_read, .write = xt3_tally_write,
          FM_CHOICES(xt3_off_on), .kind = FM_ActionKind_TOGGLE);
FM_ACTION(xt3_tally_thickness, .label = "THICKNESS", .read = xt3_thickness_read, .write = xt3_thickness_write,
          FM_CHOICES(xt3_thickness_choices));
FM_ACTION(xt3_tally_blink, .label = "BLINK", .read = xt3_blink_read, .write = xt3_blink_write,
          FM_CHOICES(xt3_off_on), .kind = FM_ActionKind_TOGGLE);
FM_ACTION(xt3_tally_target, .label = "TARGET", .read = xt3_target_read, .write = xt3_target_write,
          FM_CHOICES(xt3_target_choices));
FM_MENU(xt3_display,
    PAGE("DISPLAY/MONITORING", STATUS(Focalized_xt3TallyStatus),
        VALUE(xt3_tally_frame),
        VALUE(xt3_tally_thickness),
        VALUE(xt3_tally_blink),
        VALUE(xt3_tally_target)));
FM_MENU_ATTACH(xt3_display, IN(fujimod_setup), ORDER(3));

/* ---- HIDE FEATURES ------------------------------------------------------- */

/* A row per feature of the image (its handle is its place, from 1): SHOW or HIDE. */
static const struct FM_ActionChoiceDeclaration xt3_feature_choices[] = {{"SHOW", 0}, {"HIDE", 1}};

static int xt3_feature_read(uint32_t item)
{
    return item ? fm_feature_hidden_at(item - 1u) != 0 : 0;
}

static enum FM_Result xt3_feature_write(uint32_t item, int value)
{
    if (!item || item > fm_features_count()) return FM_Result_REJECTED;
    if ((fm_feature_hidden_at(item - 1u) != 0) == (value != 0)) return FM_Result_DONE;
    return fm_feature_set_hidden_at(item - 1u, value != 0) ? FM_Result_DONE : FM_Result_REJECTED;
}

FM_ACTION(xt3_feature_hidden, .label = "HIDE FEATURES", .read = xt3_feature_read, .write = xt3_feature_write,
          FM_CHOICES(xt3_feature_choices), .kind = FM_ActionKind_TOGGLE);

int Focalized_xt3FeatureCount(uint32_t parent)
{
    return parent ? 0 : (int)fm_features_count();
}

void Focalized_xt3FeatureNode(uint32_t item, struct FM_MenuNode *out)
{
    const char *label = item ? fm_feature_label_at(item - 1u) : "";
    unsigned int length = 0;
    out->kind = FM_MenuKind_VALUE;
    out->action = FM_Id_make(FM_ACTION_xt3_feature_hidden, 0);
    while (label[length] && length + 1u < sizeof out->label.utf8) {
        out->label.utf8[length] = label[length];
        ++length;
    }
    out->label.utf8[length] = 0;
}

FM_MENU(xt3_hide_features,
    PAGE("HIDE FEATURES", ROWS(Focalized_xt3FeatureCount, Focalized_xt3FeatureNode)));
FM_MENU_ATTACH(xt3_hide_features, IN(fujimod_setup), ORDER(4));
