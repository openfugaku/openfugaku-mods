/* What a press does with each kind of action a mod declares for a control. */
#include "../../xpp/declared.c"

#include <assert.h>

enum { SNAP, ASPECT, GUIDE, ABSENT, SHOWN, ACTIONS };
static const char *const names[ACTIONS] = {
    "snap_focus", "aspect_ratio", "next_framing_guideline", "next_photometry", "shown_only"};

volatile unsigned char ui_capture_state, ui_capture_block;
unsigned int bindings_double_tap_ms = 300;
static int rec = 1, disabled, runs, applies;
static const struct xpp_binding_provider *enrolled[ACTIONS + 1];

int x70_menu_rec_without_active_menu(void) { return rec; }
fujimod_binding_t fujimod_binding_from_name(const char *name)
{
    int index;
    for (index = 0; index < ACTIONS; ++index)
        if (!strcmp(names[index], name)) return (fujimod_binding_t)(index + 1);
    return FUJIMOD_BINDING_STOCK;
}
int bindings_xpp_register_provider(const struct xpp_binding_provider *provider)
{
    assert(provider->binding > 0 && provider->binding <= ACTIONS && !enrolled[provider->binding - 1]);
    assert(provider->action->ops->label && provider->trigger.permitted && provider->trigger.invoke);
    enrolled[provider->binding - 1] = provider;
    return 0;
}

static void run(uint32_t item) { (void)item; ++runs; }
static volatile int aspect;
static int guide;
static int read_guide(uint32_t item) { (void)item; return guide; }
static enum FM_Result write_guide(uint32_t item, int value) { (void)item; guide = value; return FM_Result_DONE; }
static int three(uint32_t item) { (void)item; return 3; }
static int none(uint32_t item) { (void)item; return 0; }
const struct FM_ActionDecl FM_actionDecl_snap = {.label = "SNAP FOCUS", .run = run};
const struct FM_ActionDecl FM_actionDecl_aspect = {.label = "ASPECT RATIO", .value = &aspect, .choice_count = 3};
const struct FM_ActionDecl FM_actionDecl_guide = {
    .label = "NEXT FRAMING GUIDELINE", .read = read_guide, .write = write_guide, .count = three};
const struct FM_ActionDecl FM_actionDecl_absent = {
    .label = "NEXT PHOTOMETRY", .read = read_guide, .write = write_guide, .count = none};
/* Read only: nothing to press. */
const struct FM_ActionDecl FM_actionDecl_shown = {.label = "SHOWN ONLY", .read = read_guide};

/* A key is 10 plus the option's place, and one option of each value may be refused. */
enum { KEY = 10, OPTIONS = 3 };
static int refused = -1, unknown_current;
static int *value_of(FM_ActionId id)
{ return FM_Id_number(id) == FM_ACTION_guide ? &guide : (int *)&aspect; }

bool FM_Action_isEnabled(FM_ActionId id) { (void)id; return !disabled; }
enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out)
{
    out->count = OPTIONS;
    out->current = unknown_current ? FM_ACTION_NONE : (uint32_t)(KEY + *value_of(id));
    return FM_Result_DONE;
}
int FM_Action_optionIndex(FM_ActionId id, uint32_t key) { (void)id; return (int)key - KEY; }
enum FM_Result FM_Action_getOption(FM_ActionId id, int index, struct FM_ActionOption *out)
{
    (void)id;
    assert(index >= 0 && index < OPTIONS);
    out->key = (uint32_t)(KEY + index);
    return FM_Result_DONE;
}
enum FM_Result FM_Action_apply(FM_ActionId id, uint32_t key)
{
    if (FM_Id_number(id) == FM_ACTION_snap) {
        assert(key == FM_ACTION_NONE);
        run(0);
        return FM_Result_DONE;
    }
    ++applies;
    if ((int)key - KEY == refused || refused == OPTIONS) return FM_Result_REJECTED;
    *value_of(id) = (int)key - KEY;
    return FM_Result_DONE;
}

static void steps_each_value(int index, const volatile int *value)
{
    const struct xpp_binding_trigger *trigger = &enrolled[index]->trigger;
    trigger->invoke();
    assert(*value == 1);
    trigger->invoke();
    assert(*value == 2);
    trigger->invoke();
    assert(*value == 0);            /* wraps */
    refused = 1;
    trigger->invoke();
    assert(*value == 2);            /* passes over a refused option */
    refused = OPTIONS;
    applies = 0;
    trigger->invoke();
    assert(*value == 2 && applies == OPTIONS); /* each option once */
    refused = -1;
    unknown_current = 1;
    trigger->invoke();
    assert(*value == 0);            /* starts at the first option */
    unknown_current = 0;
}

int main(void)
{
    const struct xpp_binding_trigger *command, *step_value;
    boot_subscriber();
    assert(!bindings_declared_status);
    assert(enrolled[SNAP] && enrolled[ASPECT] && enrolled[GUIDE]);
    assert(!enrolled[ABSENT]);      /* lists nothing on this body */
    assert(!enrolled[SHOWN]);
    assert(!strcmp(enrolled[GUIDE]->action->ops->label(enrolled[GUIDE]->action), "NEXT FRAMING GUIDELINE"));

    command = &enrolled[SNAP]->trigger;
    step_value = &enrolled[ASPECT]->trigger;
    command->invoke();
    assert(runs == 1 && !applies);
    steps_each_value(ASPECT, &aspect);
    steps_each_value(GUIDE, &guide);

    assert(command->permitted() && step_value->permitted());
    ui_capture_state = 2;
    assert(command->permitted() && step_value->permitted());
    ui_capture_state = 1;           /* a capture in progress keeps values as they are */
    assert(command->permitted() && !step_value->permitted());
    ui_capture_state = 0;
    ui_capture_block = 1;
    assert(command->permitted() && !step_value->permitted());
    ui_capture_block = 0;
    disabled = 1;
    assert(!command->permitted() && !step_value->permitted());
    disabled = 0;
    rec = 0;
    assert(!command->permitted() && !step_value->permitted());
    return 0;
}
