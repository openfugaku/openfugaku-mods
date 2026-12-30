/* The controls' computed rows over a body with a button, a dial and a lever. */
#include "../menu.c"

#include <assert.h>
#include <string.h>

enum { FUNCTION_ACTION = 0x3000, POSITION_ACTION };
FM_ActionId FM_Action_find(const char *name)
{
    return !strcmp(name, "bindings_function") ? FUNCTION_ACTION :
        !strcmp(name, "bindings_position") ? POSITION_ACTION : FM_ACTION_NONE;
}
enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out)
{ (void)id; (void)out; return FM_Result_REJECTED; }
enum FM_Result FM_Action_getOption(FM_ActionId id, int index, struct FM_ActionOption *out)
{ (void)id; (void)index; (void)out; return FM_Result_REJECTED; }
int FM_Action_optionIndex(FM_ActionId id, uint32_t key) { (void)id; (void)key; return -1; }
enum FM_Result FM_Action_apply(FM_ActionId id, uint32_t key) { (void)id; (void)key; return FM_Result_REJECTED; }

enum { BUTTON, DIAL, LEVER, CONTROLS };
static const char *const dial_labels[] = {"C", "0", "+1"}, *const lever_labels[] = {"AUTO", "MANUAL"};
static const struct FM_Control body[CONTROLS] = {
    {"q_button", "Q BUTTON", FM_ControlKind_BUTTON, 0, 0},
    {"ev_dial", "EV DIAL", FM_ControlKind_POSITION, 3, dial_labels},
    {"lever", "AUTO LEVER", FM_ControlKind_POSITION, 2, lever_labels},
};
/* Function 1 lists three values, and the others none. */
static int function[CONTROLS], values[CONTROLS][3];

int FM_ControlBinding_count(void) { return CONTROLS; }
int FM_ControlBinding_control(int control, struct FM_Control *out)
{
    if (control < 0 || control >= CONTROLS) return 0;
    *out = body[control];
    return 1;
}
int FM_ControlBinding_functionCount(int control) { return control >= 0 && control < CONTROLS ? 3 : 0; }
int FM_ControlBinding_function(int control) { return function[control]; }
void FM_ControlBinding_functionCaption(int control, int index, struct FM_Text *out)
{
    static const char *const captions[] = {"DEFAULT", "ISO", "SNAP FOCUS"};
    (void)control;
    strcpy(out->utf8, captions[index]);
}
enum FM_Result FM_ControlBinding_setFunction(int control, int index)
{
    if (index < 0 || index >= FM_ControlBinding_functionCount(control)) return FM_Result_REJECTED;
    function[control] = index;
    return FM_Result_DONE;
}
int FM_ControlBinding_valueCount(int control) { return function[control] == 1 ? 3 : 0; }
int FM_ControlBinding_value(int control, int position) { return values[control][position]; }
void FM_ControlBinding_valueCaption(int control, int value, struct FM_Text *out)
{ (void)control; out->utf8[0] = (char)('0' + value); out->utf8[1] = 0; }
enum FM_Result FM_ControlBinding_setValue(int control, int position, int value)
{
    values[control][position] = value;
    return FM_Result_DONE;
}

static struct FM_MenuNode node_of(uint32_t item)
{
    struct FM_MenuNode node = {.action = FM_ACTION_NONE};
    Controls_node(item, &node);
    return node;
}

int main(void)
{
    struct FM_ActionOption option;
    struct FM_MenuNode node;
    uint32_t button, dial, lever, row;
    int index;

    assert(Controls_count(0) == CONTROLS && !Controls_item(0, CONTROLS) && !Controls_item(0, -1));
    button = Controls_item(0, BUTTON);
    dial = Controls_item(0, DIAL);
    lever = Controls_item(0, LEVER);
    assert(button && dial && lever && button != dial && dial != lever);

    /* A button's row is its function. */
    node = node_of(button);
    assert(node.kind == FM_MenuKind_VALUE && node.action == FUNCTION_ACTION);
    assert(!strcmp(node.label.utf8, "Q BUTTON") && !strcmp(node.value.utf8, "DEFAULT"));
    assert(!Controls_count(button) && !Controls_item(button, 0) && !Controls_parent(button));
    assert(function_write(button, 2) == FM_Result_DONE && function_read(button) == 2);
    assert(function_write(button, 3) == FM_Result_REJECTED);
    assert(!strcmp(node_of(button).value.utf8, "SNAP FOCUS"));

    /* A control with positions is a page: FUNCTION, then its positions,
     * which wait for a function that lists values. */
    node = node_of(dial);
    assert(node.kind == FM_MenuKind_PAGE && node.action == FM_ACTION_NONE && !strcmp(node.label.utf8, "EV DIAL"));
    assert(Controls_count(dial) == 4 && Controls_count(lever) == 3 && !Controls_item(lever, 3));
    row = Controls_item(dial, 0);
    node = node_of(row);
    assert(!strcmp(node.label.utf8, "FUNCTION") && node.action == FUNCTION_ACTION);
    assert(Controls_parent(row) == dial && !Controls_count(row));
    assert(node_of(Controls_item(dial, 1)).status == FM_MenuStatus_HIDDEN);
    assert(function_write(row, 1) == FM_Result_DONE && function[DIAL] == 1 && function[LEVER] == 0);
    for (index = 0; index < 3; ++index) {
        row = Controls_item(dial, index + 1);
        node = node_of(row);
        assert(node.status == FM_MenuStatus_ENABLED && node.action == POSITION_ACTION);
        assert(!strcmp(node.label.utf8, dial_labels[index]) && Controls_parent(row) == dial);
        assert(value_count(row) == 3 && value_write(row, 2 - index) == FM_Result_DONE);
        assert(value_read(row) == 2 - index && values[DIAL][index] == 2 - index);
    }
    assert(node_of(Controls_item(lever, 1)).status == FM_MenuStatus_HIDDEN && !values[LEVER][0]);
    value_option(row, 1, &option);
    assert(option.key == 1 && option.allowed && !strcmp(option.caption.utf8, "1"));

    /* A handle no control has says nothing. */
    assert(node_of(CONTROL_ROW + CONTROLS).action == FM_ACTION_NONE);
    assert(!Controls_count(CONTROL_ROW + CONTROLS));
    return 0;
}
