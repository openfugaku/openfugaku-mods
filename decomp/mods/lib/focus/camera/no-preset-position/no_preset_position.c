/* The answers of a body that does not report the lens position in the frame it moves in. */
#include "../../include/fm_focus_preset.h"

int FM_FocusPreset_tracksPosition(void) { return 0; }
unsigned int FM_FocusPreset_recState(void) { return 0; }
int FM_FocusPreset_recIdle(void) { return 0; }
int FM_FocusPreset_focusLocked(void) { return 0; }
int FM_FocusPreset_position(void) { return -32768; }
unsigned int FM_FocusPreset_measuredDirection(void) { return 2; }
int FM_FocusPreset_positionMatches(int position) { (void)position; return 0; }
int FM_FocusPreset_rawPosition(void) { return -32768; }
unsigned int FM_FocusPreset_direction(void) { return 2; }
int FM_FocusPreset_moving(void) { return 0; }
int FM_FocusPreset_aim(int target) { return target; }
unsigned int FM_FocusPreset_context(void) { return 0; }
unsigned int FM_FocusPreset_pressContext(void) { return 0; }
int FM_FocusPreset_savedTarget(int position, unsigned int direction, int *target)
{
    (void)position;
    (void)direction;
    (void)target;
    return 0;
}
int FM_FocusPreset_move(int start, int destination, unsigned int state, int *result)
{
    (void)start;
    (void)destination;
    (void)state;
    (void)result;
    return 0;
}
int FM_FocusPreset_instantAf(int release, unsigned int key) { (void)release; (void)key; return 0; }
int snap_bound_position(int position) { return position; }
int FM_FocusPreset_overlayVisible(void) { return 0; }
void FM_FocusPreset_consumeInput(void) {}
void FM_FocusPreset_redraw(void) {}
void FM_FocusPreset_text(char *text, int column, int row, int clear)
{
    (void)text;
    (void)column;
    (void)row;
    (void)clear;
}
