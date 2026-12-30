/* The mode as one more row in stock's DRIVE screen, after DR BKT; it is not a
 * choice in Q or Fn. Choosing it sets stock DRIVE to STILL IMAGE and turns the
 * feature on; choosing any stock DRIVE, in the screen, Q or Fn, turns it off. */
#include "fm_event.h"
#include "fm_action.h"
#include "fm_actions.h"
#include "x70_menu.h"
#include "fm_capture_sequence.h"
#include "x70_drive_modes.h"
#include "fm_features.h"
#include "../include/fm_still_drive_mode.h"
#include <string.h>
#include "fm_stock_display.h"
#include "x70_action_resources.h"

#define STILL_IMAGE 0               /* stock DRIVE value of STILL IMAGE */
#define DR_BKT 5                    /* stock DRIVE category the mode follows */

FM_NOTICE_EVENT_DEFINE(FM_StillDriveModesCollect);

static const struct FM_StillDriveMode *mode;
X70_SHARED int FM_StillDriveMode_screenStatus;
X70_SHARED static FM_ActionToken applying;
X70_SHARED static bool choosing;

int FM_StillDriveMode_register(const struct FM_StillDriveMode *offered)
{
    if (mode) return -28;
    mode = offered;
    return 0;
}

int FM_StillDriveMode_enabled(const struct FM_StillDriveMode *of, int saved)
{
    (void)of;
    return saved;
}

/* The ON/OFF action, which saves the value. */
static bool turn(bool on)
{
    char action[48];
    size_t length = strlen(mode->name);
    if (length + sizeof "_enabled" > sizeof action) return false;
    memcpy(action, mode->name, length);
    memcpy(action + length, "_enabled", sizeof "_enabled");
    return FM_Action_apply(FM_Action_find(action), on) == FM_Result_DONE && !*mode->enabled == !on;
}

static int selected(void) { return mode && *mode->enabled && FM_CaptureSequence_isSingleFrame(); }

/* The STILL IMAGE the mode applies itself leaves it on. */
static void stock_selected(void)
{
    if (!choosing && *mode->enabled)
        (void)turn(false);
}

static void settled(FM_ActionToken token, enum FM_ActionCompletion completion)
{
    applying = 0;
    choosing = false;
    if (completion == FM_ACTION_COMMITTED)
        (void)turn(true);
    FM_ActionsRelease(token);
}

static void completed(void *unused, FM_ActionToken token, enum FM_ActionCompletion completion)
{
    (void)unused;
    if (token && token == applying && completion != FM_ACTION_PENDING)
        settled(token, completion);
}

/* A stock DRIVE chosen in Q or Fn turns the mode off. */
static void native_chosen(void *unused, struct FM_ActionRef ref)
{
    struct FM_ActionRef drive = FM_ActionsFind("drive");
    (void)unused;
    if (ref.declaration == drive.declaration && ref.instance == drive.instance)
        stock_selected();
}

static const struct FM_ActionObserver observer = {.completed = completed, .native_chosen = native_chosen};

/* Choosing the mode in stock's DRIVE screen sets stock DRIVE to STILL IMAGE,
 * then turns the feature on. */
static void activate(void)
{
    struct FM_ActionRef ref = FM_ActionsFind("drive");
    struct FM_ActionDescription action;
    struct FM_ActionRequest request;
    enum FM_ActionCompletion completion;
    if (choosing || !FM_ActionsDescribe(ref, &action)) return;
    choosing = true;
    request = FM_ActionsApply(ref, (struct FM_ActionSelection){STILL_IMAGE, action.revision});
    if (request.admission != FM_ACTION_ACCEPTED)
        choosing = false;
    else if (FM_ActionsOutcome(request.token, &completion) && completion != FM_ACTION_PENDING)
        settled(request.token, completion);
    else
        applying = request.token;
}

static const char *screen_labels[1];
X70_SHARED static struct x70_drive_mode screen_mode;

static void show_on_screen(void);

static void offer(void)
{
    unsigned int icon;
    FM_StillDriveModesCollect_emit();
    if (!mode) return;
    /* The ON/OFF row's icon is the mode's DRIVE artwork, drawn like stock's
     * BKT values. */
    icon = x70_menu_artwork_icon(mode->item, -1, X70_MENU_ICON);
    screen_labels[0] = mode->item->label;
    (void)FM_ActionsObserve(&observer);
    screen_mode = (struct x70_drive_mode){.icon = icon, .label = mode->item->label,
        .after = DR_BKT, .setting = x70_menu_item_setting(mode->item), .first_key = 1,
        .count = 1, .plain = 1, .labels = screen_labels, .selected = selected,
        .stock_selected = stock_selected, .activate = activate, .own_action = 1};
    show_on_screen();
}
FM_ON(FM_BootScreenOn, offer);

/* Live view shows the mode's icon where stock shows a BKT DRIVE. */
static uint32_t live_view_artwork(void *self)
{
    (void)self;
    return screen_mode.icon && selected() && x70_menu_rec_without_active_menu() ?
        x70_action_resource_artwork(screen_mode.icon) : 0;
}
FM_STOCK_DISPLAY_ADD(160, live_view, FM_STOCK_DISPLAY_PLACE_DRIVE, live_view_artwork, 0);

/* Hidden, the mode leaves stock's DRIVE screen as it is. */
static void show_on_screen(void)
{
    if (!screen_mode.icon) return;
    if (mode->hidden()) x70_drive_mode_unregister(&screen_mode);
    else FM_StillDriveMode_screenStatus = x70_drive_mode_register(&screen_mode);
}
FM_ON(FM_FeaturesChanged, show_on_screen);
