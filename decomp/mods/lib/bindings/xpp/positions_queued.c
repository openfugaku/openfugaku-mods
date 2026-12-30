/* Queued position scheduling: every binding change, value edit, decode and
 * move outside REC marks its control, and the UI task applies once the camera
 * is in REC, retrying the post until then. A published binding also hands
 * stock the notch it reads now, through xpp_stock_key_post as a physical
 * detent: the physical notch again for a control set back to DEFAULT, the
 * adapter's virtual notch for a remap (bindings_stock_remap_position). */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_menu_events.h"
#include "x70_menu.h"
#include "xpp_stock_ui.h"
#include "x70_lifetime.h"
#include "fujimod_bindings.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "bindings_positions.h"
#include "bindings_stock.h"
#include "menu_options.h"

static unsigned int position_apply_pending, position_stock_pending;
/* Positions holding a mod's option whose value is not known yet: a recipe or a
 * ratio that is still being read from the card. */
static unsigned int position_waiting;
static volatile int positions_posted;
static struct x70_timer position_retry_timer;

void bindings_positions_published(int control, int stock)
{
    if (!stock) __atomic_fetch_or(&position_apply_pending, 1u << control, __ATOMIC_RELEASE);
    __atomic_fetch_or(&position_stock_pending, 1u << control, __ATOMIC_RELEASE);
}

void bindings_positions_value_set(int control)
{
    __atomic_fetch_or(&position_apply_pending, 1u << control, __ATOMIC_RELEASE);
    bindings_positions_post();
}

void bindings_positions_rebound(void)
{ bindings_positions_post(); }

void bindings_positions_input(int context)
{
    if (context) bindings_positions_post();
}

void bindings_positions_moved(int control)
{
    __atomic_fetch_or(&position_apply_pending, 1u << control, __ATOMIC_RELEASE);
    bindings_positions_post();
}

void bindings_positions_decoded(void)
{
    unsigned int apply = 0;
#define RELOAD_POSITION(id, name) \
    if (action_count(bindings_action(READ(fujimod_bindings[FUJIMOD_CONTROL_##id]))) || \
        bindings_menu_option(READ(fujimod_bindings[FUJIMOD_CONTROL_##id]))) \
        apply |= 1u << FUJIMOD_CONTROL_##id;
    FUJIMOD_POSITION_FIELDS(RELOAD_POSITION)
#undef RELOAD_POSITION
    __atomic_fetch_or(&position_apply_pending, apply, __ATOMIC_RELEASE);
}

static void wait_for_list(unsigned int control)
{
    if (bindings_menu_option(READ(fujimod_bindings[control])))
        __atomic_fetch_or(&position_waiting, 1u << control, __ATOMIC_RELEASE);
}

/* A mod's list changed: recipes calls this (weak there), and the declared rows' event follows theirs. */
void bindings_option_lists_changed(void)
{
    const unsigned int waiting = __atomic_exchange_n(&position_waiting, 0, __ATOMIC_ACQ_REL);
    if (!waiting) return;
    __atomic_fetch_or(&position_apply_pending, waiting, __ATOMIC_RELEASE);
    bindings_positions_post();
}
FM_ON(FM_MenuChanged, bindings_option_lists_changed);

/* Settings decode runs on the settings task; stock setters belong to the UI task.
 * A decoded dial map is applied there only after the camera has returned to REC. */
static void apply_positions(void)
{
    unsigned int control;
    if (!x70_menu_rec_without_active_menu()) return;
    unsigned int apply = __atomic_exchange_n(&position_apply_pending, 0, __ATOMIC_ACQUIRE);
    unsigned int stock = __atomic_exchange_n(&position_stock_pending, 0, __ATOMIC_ACQUIRE);
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        const struct fujimod_control *physical = &fujimod_controls[control];
        const struct fujimod_action *action = bindings_action(READ(fujimod_bindings[control]));
        int position;
        unsigned int value;
        if (physical->kind != FUJIMOD_CONTROL_POSITION) continue;
        unsigned int bit = 1u << control;
        if (stock & bit) {
            /* Press-only position notifications follow the same stock queue
             * route as the scanner. The native bitmap can still name the
             * previous stock position after the filter consumed a move. */
            if (action) {
                position = bindings_stock_remap_position((int)control);
            } else {
                position = READ(bindings_control_positions[control]);
                if (position < 0) position = bindings_stock_position((int)control);
            }
            if (position >= 0 && position < physical->count &&
                xpp_stock_key_post(physical->keys[position], 0))
                __atomic_fetch_or(&position_stock_pending, bit, __ATOMIC_RELAXED);
        }
        if (FUJIMOD_BINDING_HAS_DRIVE && control == FUJIMOD_CONTROL_DRIVE_DIAL) {
            bindings_positions_apply_drive();
            continue;
        }
        if (!action || !(apply & bit)) continue;
        if (!action_count(action)) { wait_for_list(control); continue; }
        position = READ(bindings_control_positions[control]);
        if (position < 0) {
            position = bindings_stock_position((int)control);
            if (position >= 0) WRITE(bindings_control_positions[control], position);
        }
        if (position < 0 || position >= physical->count) continue;
        value = bindings_position_value((int)control, (unsigned int)position);
        if (value == ACTION_VALUE_NONE) wait_for_list(control);
        if (value != ACTION_VALUE_NONE && action_current(action) != value) {
            action_apply(action, value);
#ifdef XPP_CONTROLS_DIAL_PAGE
            /* A recipe is not loaded while a card request is in flight: again later. */
            if (READ(fujimod_bindings[control]) == FUJIMOD_BINDING_SELECT_RECIPE &&
                action_current(action) != value)
                __atomic_fetch_or(&position_apply_pending, bit, __ATOMIC_RELEASE);
#endif
        }
    }
}

static int position_work_pending(void)
{
    return __atomic_load_n(&position_apply_pending, __ATOMIC_RELAXED) ||
        __atomic_load_n(&position_stock_pending, __ATOMIC_RELAXED);
}

static void position_retry_due(void)
{
    WRITE(positions_posted, 0);
    bindings_positions_post();
}

static void defer_positions(void)
{
    /* The timer only retries the post. The native setters and menu-state
     * reads run on the UI task, after the menu closes or REC resumes. */
    if (x70_timer_start(&position_retry_timer, X70_TIMER_ONESHOT, 100, position_retry_due))
        WRITE(positions_posted, 0);
}

static void apply_posted_positions(void)
{
    apply_positions();
    WRITE(positions_posted, 0);
    if (position_work_pending() &&
        __sync_bool_compare_and_swap(&positions_posted, 0, 1)) defer_positions();
}

void bindings_positions_post(void)
{
    if (!position_work_pending()) return;
    if (!__sync_bool_compare_and_swap(&positions_posted, 0, 1) ||
        !x70_menu_post(apply_posted_positions)) return;
    defer_positions();
}
