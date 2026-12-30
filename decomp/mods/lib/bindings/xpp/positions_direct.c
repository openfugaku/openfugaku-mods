/* Direct position scheduling: a post applies every bound position control's
 * mapped value at the notch the engine tracks, once, if the camera is in REC
 * then. A binding change or a value edit hands stock nothing and applies at the
 * next physical input or settings decode; the drive dial, which carries DRIVE
 * modes, the engine also applies on the return to REC. */
#include "x70mod.h"
#include "x70_menu.h"
#include "fujimod_bindings.h"
#include "fujimod_actions.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "bindings_positions.h"

static volatile int positions_posted;

void bindings_positions_published(int control, int stock)
{ (void)control; (void)stock; }

void bindings_positions_value_set(int control)
{ (void)control; }

void bindings_positions_rebound(void)
{
}

void bindings_positions_input(int context)
{ (void)context; }

/* The engine also reports a bound dial turned outside REC; that waits for the
 * next input. A drive dial's mode was registered or carried: apply it now. */
void bindings_positions_moved(int control)
{
    if (FUJIMOD_BINDING_HAS_DRIVE && control == FUJIMOD_CONTROL_DRIVE_DIAL)
        bindings_positions_post();
}

void bindings_positions_decoded(void)
{
}

/* Nothing waits for a list here; recipes calls this (weak there) when its list
 * changes. */
void bindings_option_lists_changed(void)
{
}

/* Settings decode runs on the settings task; stock setters belong to the UI task.
 * A decoded dial map is applied there only after the camera has returned to REC. */
static void apply_positions(void)
{
    unsigned int control;
    if (!x70_menu_rec_without_active_menu()) return;
    for (control = 0; control < FUJIMOD_CONTROL_COUNT; ++control) {
        const struct fujimod_control *physical = &fujimod_controls[control];
        const struct fujimod_action *action = bindings_action(READ(fujimod_bindings[control]));
        int position;
        unsigned int value;
        if (physical->kind != FUJIMOD_CONTROL_POSITION) continue;
        if (FUJIMOD_BINDING_HAS_DRIVE && control == FUJIMOD_CONTROL_DRIVE_DIAL) {
            bindings_positions_apply_drive();
            continue;
        }
        if (!action_count(action)) continue;
        position = READ(bindings_control_positions[control]);
        if (position < 0 || position >= physical->count) continue;
        value = bindings_position_value((int)control, (unsigned int)position);
        if (value != ACTION_VALUE_NONE && action_current(action) != value)
            action_apply(action, value);
    }
}

static void apply_posted_positions(void)
{
    WRITE(positions_posted, 0);
    apply_positions();
}

void bindings_positions_post(void)
{
    if (!__sync_bool_compare_and_swap(&positions_posted, 0, 1) ||
        !x70_menu_post(apply_posted_positions)) return;
    WRITE(positions_posted, 0);
}
