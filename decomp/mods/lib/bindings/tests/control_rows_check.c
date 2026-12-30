/* The functions the controls' rows offer (../core/control_rows.c), and what listing them costs. */
#include "utest.h"
#include "../core/control_rows.c"

const struct fujimod_binding_choice fujimod_binding_choices[] = {{0}, {1}, {2}};
const struct fujimod_control fujimod_controls[] = {{FUJIMOD_CONTROL_TURNING}, {FUJIMOD_CONTROL_BUTTON}};
volatile int fujimod_bindings[FUJIMOD_CONTROL_COUNT];
struct x70_settings_file fujimod_bindings_settings;
static int clarity_built = 1;
static unsigned int asked;

int bindings_action_enrolled(int binding)
{
    ++asked;
    return binding == FUJIMOD_BINDING_CLARITY ? clarity_built :
        binding == FUJIMOD_BINDING_FRAMING_GUIDELINE || binding == FUJIMOD_BINDING_NEXT_FRAMING_GUIDELINE;
}
int bindings_key_allowed(int control, int binding)
{ return control == FUJIMOD_CONTROL_QUICK_MENU_BUTTON && binding == FUJIMOD_BINDING_ACT_AS_AEL; }
const char *bindings_key_label(int binding) { return binding == FUJIMOD_BINDING_ACT_AS_AEL ? "AE LOCK" : 0; }
int bindings_action_label(int binding, char *out, unsigned int capacity)
{ (void)capacity; out[0] = (char)('0' + binding); out[1] = 0; return 1; }
int bindings_action_press_label(int binding, char *out, unsigned int capacity)
{ return bindings_action_label(binding, out, capacity); }
unsigned int bindings_action_options(int binding) { (void)binding; return 0; }
unsigned int bindings_action_key_at(int binding, unsigned int index) { (void)binding; return index; }
int bindings_action_option_label(int binding, unsigned int index, char *out, unsigned int capacity)
{ (void)binding; (void)index; (void)out; (void)capacity; return 0; }
int bindings_action_index(int binding, unsigned int key) { (void)binding; return (int)key; }
unsigned int bindings_stock_caption_resource(int binding, unsigned int key) { (void)binding; (void)key; return 0; }
unsigned int bindings_position_value(int control, unsigned int position) { (void)control; return position; }
void bindings_position_set(int control, unsigned int position, unsigned int key)
{ (void)control; (void)position; (void)key; }
void fujimod_binding_set(int control, int binding) { fujimod_bindings[control] = binding; }
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket)
{ (void)file; (void)ticket; }
int FM_Control_get(unsigned int index, struct FM_Control *out) { (void)index; (void)out; return 1; }

enum { DIAL, Q };

/* Every function of a control by its place in the list, which the count, the current one and a write agree on. */
static int lists(int place, const int *expected, int count)
{
    int index;
    if (FM_ControlBinding_functionCount(place) != count) return 0;
    for (index = 0; index < count; ++index)
        if (FM_ControlBinding_setFunction(place, index) != FM_Result_DONE ||
            fujimod_bindings[place] != expected[index] || FM_ControlBinding_function(place) != index) return 0;
    return FM_ControlBinding_setFunction(place, count) == FM_Result_REJECTED;
}

UTEST(control_rows, a_dial_lists_default_the_stock_actions_and_the_built_ones)
{
    const int every[] = {0, 1, 2, 3, 4, 5}, without_clarity[] = {0, 1, 2, 4, 5};
    clarity_built = 1;
    EXPECT_TRUE(lists(DIAL, every, 6));
    clarity_built = 0;
    EXPECT_TRUE(lists(DIAL, without_clarity, 5));
    clarity_built = 1;
}

UTEST(control_rows, a_button_lists_the_guide_once_and_then_the_other_buttons)
{
    const int offered[] = {0, 1, 2, 3, 4, 6};
    fujimod_bindings[Q] = FUJIMOD_BINDING_STOCK;
    EXPECT_TRUE(lists(Q, offered, 6));
}

/* A menu asks this for every row it draws, and an enrolled action is found by name among every mod's options. */
UTEST(control_rows, listing_the_functions_asks_once_whether_each_is_enrolled)
{
    const unsigned int actions = FUJIMOD_BINDING_COUNT - FUJIMOD_BINDING_STOCK_ACTIONS - 1;
    struct FM_Text caption;
    fujimod_bindings[DIAL] = FUJIMOD_BINDING_NEXT_FRAMING_GUIDELINE;
    asked = 0;
    (void)FM_ControlBinding_functionCount(DIAL);
    EXPECT_LE(asked, actions);
    asked = 0;
    (void)FM_ControlBinding_function(DIAL);
    EXPECT_LE(asked, actions);
    asked = 0;
    FM_ControlBinding_functionCaption(DIAL, 5, &caption);
    EXPECT_LE(asked, actions);
}

UTEST_MAIN()
