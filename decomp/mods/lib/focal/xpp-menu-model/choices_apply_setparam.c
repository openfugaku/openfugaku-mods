/* focal/xpp-menu-model's choice apply through stock's setparam path, on the X-Processor Pro bodies
 * and the X-T4 2.12, which link no stock settings rows service. The lib.json wiring builds this
 * file there and choices_apply_rows.c on the X-T3, X-E4 and X-S10. */
#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"
#include "choices_apply.h"
#ifndef __has_include
#define __has_include(header) 0
#endif
#if __has_include("focal_xpp_menu_model_target.generated.h")
#include "focal_xpp_menu_model_target.generated.h"
#endif

/* The flags the stock menu records with a value it applies from a list. */
#define APPLY_FLAGS 0xf000u
#define UI_MODE_REC 3u

extern volatile unsigned char ui_mode;
/* Stock's menu session flag (byte getter 0xf223e8, set while the stock menu node is up). The apply
 * and dependency code of several settings (AF MODE's ALL flag, the menu-open bit it hands to the
 * shooting task) branches on it, so the page raises it for the length of one apply; bodies whose
 * target names no such flag apply as before. */
extern volatile unsigned char menu_open __attribute__((weak));
/* The stock menu's setp_apply_row hook, which runs a mod's apply() for its extra key and clears
 * the mod's key for a stock one; the Focal page is not the stock menu, so it asks directly. */
extern int xpp_menu_stock_apply(unsigned int *args) __attribute__((weak));
extern void xpp_menu_stock_forwarded(unsigned int property, unsigned int key) __attribute__((weak));
extern unsigned int setp_effective_get(unsigned int property);
extern int setp_check_dependencies(unsigned int level, unsigned int property, unsigned int row);
extern void menu_setparam(unsigned int property, unsigned int row, unsigned int flags);
extern void setp_apply_row(unsigned int property, unsigned int value);
extern void ui_setp_publish_after_apply(void);
/* The ui task's REC parameter publish (input settings to reccont) and stock's refusal test for it;
 * bodies whose target names neither never publish here. */
extern int rec_setparam(void) __attribute__((weak));
extern int rec_setparam_blocked(void) __attribute__((weak));
/* Stock's property-to-INPUT sync (setp_get -> setter for every property). In REC the readers of
 * several settings (DUAL DISPLAY, AF-C) take the INPUT copy, which stock refreshes only when the
 * record mode changes, so a stored value is invisible until it runs. */
extern void input_sync_from_settings(void) __attribute__((weak));
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c,
                          unsigned int d);

/* setp_apply_row copies the menu session flag into a bit of INPUT's power-save word, and a publish carries
 * it to the shooting task: a menu is open, so exposure stops following and the shutter is ignored. Stock's
 * menu clears the bit as it closes and publishes once more. A body whose applier does so names the bit in
 * the target field setp_menu_open_bit (the X-T4 2.12); on the others the apply publishes at once. */
#ifdef FOCAL_XPP_MENU_MODEL_SETP_MENU_OPEN_BIT
extern volatile unsigned int input_power_save_timing;
extern void ui_input_set_power_save_timing(unsigned int word);
/* xt3_quick_movie_sets.c, which that body links: a row only Q lists that stock applies by another command. */
extern int Focal_xt3QuickMovieApply(const unsigned int *row);
#define Q_ROW_APPLIED(row) Focal_xt3QuickMovieApply(row)
#include "x70_lifetime.h"
#include "x70_menu.h"
static unsigned char publish_wanted;

/* The closing publish. While stock refuses one (rec_setparam_blocked: a half-press or an exposure), it waits and is
 * asked again on the UI task: dropped, the shooting task would keep its older settings until something else
 * publishes. The publish hands over the whole INPUT as it is then, so a second one changes nothing. */
enum { PUBLISH_RETRY_MS = 100, PUBLISH_RETRIES = 600 };
static struct x70_timer publish_timer;
static unsigned int publish_retries;
static void publish_retry(void);
static void publish_due(void) { (void)x70_menu_post(publish_retry); }
static void publish_or_wait(void)
{
    if (!rec_setparam || !rec_setparam_blocked) return;
    if (!rec_setparam_blocked()) {
        publish_retries = 0;
        (void)rec_setparam();
    } else if (publish_retries) {
        --publish_retries;
        (void)x70_timer_start(&publish_timer, X70_TIMER_ONESHOT, PUBLISH_RETRY_MS, publish_due);
    }
}
static void publish_retry(void)
{
    if (!publish_retries) return; /* a later apply published */
    if (menu_open) publish_retries = 0; /* stock's menu publishes as it closes */
    else publish_or_wait();
}

/* The page's apply has lowered the session flag again: what stock does as its menu closes. */
static void menu_session_closed(void)
{
    ui_input_set_power_save_timing(input_power_save_timing & ~(unsigned int)FOCAL_XPP_MENU_MODEL_SETP_MENU_OPEN_BIT);
    if (!publish_wanted) return;
    publish_retries = PUBLISH_RETRIES;
    publish_or_wait();
}
#else
#define Q_ROW_APPLIED(row) 0
#endif

static int apply_choice(const struct Focalized_XppChoices *choices, unsigned int index,
                        unsigned int *group_held)
{
    const struct Focalized_XppChoice *choice;
    int dependency, publishes, by_mod = 0;
    unsigned int liked;
    if (index >= choices->count) return 0;
    choice = &choices->choice[index];
    /* A mod's row is applied by the mod's handler, not the stock setparam path. */
    if (choices->mod) return choice->allowed && xpp_menu_property_choose(choices->property, choice->key);
    liked = like_key(choice->property, choice->key);
    if (ui_mode != UI_MODE_REC || !choice->allowed) return 0;
    if (choice->availability == FOCALIZED_XPP_AVAILABILITY_STOCK_TABLE &&
        !avail_is_allowed(input_record_mode, choice->property, liked))
        return 0;
    dependency = publishes = setp_check_dependencies(3u, choice->property, liked);
    if (!dependency) dependency = setp_check_dependencies(2u, choice->property, liked);
    if (!dependency) dependency = setp_check_dependencies(1u, choice->property, liked);
    if (!dependency) return 0;
    /* REC has no dispatcher for a recorded UI_EXE_SETPARAM (only menu states consume it), so the
     * page runs the stock apply itself: record the command as the stock menu does, apply it with
     * the stock applier that reads the recorded flags, publish the change, then clear the slot so
     * no later dispatcher replays it. The parent row's value goes first, then the child's. */
    if (choice->parent_key) {
        menu_setparam(choices->property, choice->parent_key, APPLY_FLAGS);
        setp_apply_row(choices->property, choice->parent_key);
        if (group_held) *group_held = setp_effective_get(choice->property);
    }
    menu_setparam(choice->property, liked, APPLY_FLAGS);
    {
        unsigned int args[2] = { choice->property, choice->key };
        by_mod = xpp_menu_stock_apply && xpp_menu_stock_apply(args);
        const int forwarded = args[0] != choice->property || args[1] != choice->key;
        if (!by_mod && forwarded && xpp_menu_stock_forwarded) xpp_menu_stock_forwarded(args[0], args[1]);
        else if (!by_mod && !Q_ROW_APPLIED(args)) setp_apply_row(args[0], args[1]);
    }
    ui_exe_record(0, 0, 0, 0, 0);
    ui_setp_publish_after_apply();
    /* Stock's executer then hands the changed input settings to the shooting task (SHUTTER TYPE,
     * and every setting its level-3 dependency test names); setp_apply_row alone only stores them. */
#ifdef FOCAL_XPP_MENU_MODEL_SETP_MENU_OPEN_BIT
    publish_wanted = publishes != 0; /* menu_session_closed */
#else
    if (publishes && rec_setparam && rec_setparam_blocked && !rec_setparam_blocked()) (void)rec_setparam();
#endif
    /* A setting whose REC reader (the one the shooting side uses, unlike the page's SET-UP read)
     * still answers the old value: reflect the stored properties as stock does when the record
     * mode changes. A value a mod's own handler took (an extra row) stores no stock property, and
     * the sync would hand the mod's state back to stock's. */
    if (!by_mod && input_sync_from_settings && setp_effective_get(choice->property) != choice->key)
        input_sync_from_settings();
    return 1;
}

/* Stock applies a picked value inside its menu session (menu_open is 1 from the menu's first
 * frame); the Focal page is up without that session, so the session flag is held for the apply.
 *
 * A row of a shared slot property applies with stock's open-row byte naming the row's button, as
 * stock's own list leaves it; a refused apply puts the byte back. slot_byte is 0 on a body that does
 * not locate the byte (the weak symbol would sit at address 0, which faults once the firmware has
 * moved its exception vectors), and for every row with no button slot. */
int Focalized_xppMenuApplyChoice(const struct Focalized_XppChoices *choices, unsigned int index)
{
    return Focalized_xppMenuApplyGroupChoice(choices, index, 0);
}

int Focalized_xppMenuApplyGroupChoice(const struct Focalized_XppChoices *choices,
                                      unsigned int index, unsigned int *group_held)
{
    unsigned char was;
    int applied;
    if (choices->slot_byte) *choices->slot_byte = choices->slot_button;
    if (!&menu_open) return apply_choice(choices, index, group_held);
    was = menu_open;
    menu_open = 1;
#ifdef FOCAL_XPP_MENU_MODEL_SETP_MENU_OPEN_BIT
    publish_wanted = 0;
#endif
    applied = apply_choice(choices, index, group_held);
    menu_open = was;
#ifdef FOCAL_XPP_MENU_MODEL_SETP_MENU_OPEN_BIT
    if (!was) menu_session_closed();
#endif
    return applied;
}

