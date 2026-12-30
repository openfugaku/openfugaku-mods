/* The catalog action provider over a fake enrollment table: an enrollment's
 * number is its place in enrollment order, and each enrollment answers the
 * four operations through the old record it still holds. */
#include "fm_action.h"
#include "fujimod_actions.h"
#include "x70_qfn.h"
#include "utest.h"

#include <string.h>

/* One fake enrollment: the old record's operations read these fields. */
struct fake {
    struct x70_qfn_binding binding;
    struct x70_mod_setting setting;
    const char *label;
    const char *option_names[4];
    const char *captions[4];
    unsigned int keys[4];
    unsigned int count;
    unsigned int current;
    int disabled;
    int applied;
    unsigned int applied_key;
};

static struct fake color;
static struct fake mode;
static struct fake steps;
static struct fake declared;
static struct fake run;
static struct fake late;
static int late_enrolled;
static int command_runs;
/* How many times an option's caption was read. */
static int option_reads;

static const struct x70_qfn_binding *enrollments[8];
static unsigned char declared_enrollment[8];
static unsigned int enrollment_count;

/* The provider reads the enrollments in order. */
unsigned int x70_qfn_binding_count(void)
{ return enrollment_count; }

const struct x70_qfn_binding *x70_qfn_binding_at(unsigned int index)
{ return index < enrollment_count ? enrollments[index] : 0; }

int x70_qfn_binding_is_declared(unsigned int index)
{ return index < enrollment_count && declared_enrollment[index]; }

const struct x70_qfn_binding *x70_qfn_binding_named(const char *name)
{
    unsigned int index;
    for (index = 0; index < enrollment_count; ++index)
        if (!strcmp(enrollments[index]->name, name)) return enrollments[index];
    return 0;
}

static struct fake *fake_of(const struct fujimod_action *action)
{ return (struct fake *)((char *)action - __builtin_offsetof(struct fake, binding.action)); }

static unsigned int fake_count(const struct fujimod_action *action)
{ return fake_of(action)->count; }

static unsigned int fake_key(const struct fujimod_action *action, unsigned int index)
{
    const struct fake *fake = fake_of(action);
    return index < fake->count ? fake->keys[index] : ACTION_VALUE_NONE;
}

static unsigned int fake_current(const struct fujimod_action *action)
{ return fake_of(action)->current; }

static int fake_allowed(const struct fujimod_action *action, unsigned int key)
{
    const struct fake *fake = fake_of(action);
    unsigned int index;
    if (fake->disabled) return 0;
    for (index = 0; index < fake->count; ++index)
        if (fake->keys[index] == key) return 1;
    return 0;
}

static void fake_apply(const struct fujimod_action *action, unsigned int key)
{
    struct fake *fake = fake_of(action);
    unsigned int index;
    for (index = 0; index < fake->count; ++index)
        if (fake->keys[index] == key) {
            fake->current = key;
            fake->applied_key = key;
            ++fake->applied;
        }
}

static void fake_caption(const struct fujimod_action *action, unsigned int key,
                         char *out, unsigned int capacity)
{
    const struct fake *fake = fake_of(action);
    unsigned int index, length;
    ++option_reads;
    if (!out || !capacity) return;
    out[0] = 0;
    for (index = 0; index < fake->count; ++index)
        if (fake->keys[index] == key) {
            for (length = 0; fake->captions[index][length] && length + 1 < capacity; ++length)
                out[length] = fake->captions[index][length];
            out[length] = 0;
        }
}

static unsigned int fake_artwork(const struct fujimod_action *action, unsigned int key)
{
    return key == 10u ? 0x1234u : 0;
}

static const char *fake_name(const struct fujimod_action *action, unsigned int key)
{
    const struct fake *fake = fake_of(action);
    unsigned int index;
    for (index = 0; index < fake->count; ++index)
        if (fake->keys[index] == key) return fake->option_names[index];
    return 0;
}

static unsigned int fake_named(const struct fujimod_action *action, const char *name)
{
    const struct fake *fake = fake_of(action);
    unsigned int index;
    for (index = 0; index < fake->count; ++index)
        if (!strcmp(fake->option_names[index], name)) return fake->keys[index];
    return ACTION_VALUE_NONE;
}

static const char *fake_label(const struct fujimod_action *action)
{ return fake_of(action)->label; }

static const struct fujimod_action_ops fake_ops = {
    fake_count, fake_key, fake_current, fake_allowed, fake_apply,
    fake_caption, fake_artwork, fake_name, fake_named, fake_label,
};

static int fake_row_status(void *context)
{ return ((struct fake *)context)->disabled ? 2 : 0; }

static void command_run(void *context)
{
    (void)context;
    ++command_runs;
}

static void setup(struct fake *fake, const char *name, unsigned int directional)
{
    memset(fake, 0, sizeof *fake);
    fake->binding.action.ops = &fake_ops;
    fake->binding.action.directional = (unsigned char)directional;
    fake->binding.name = name;
    fake->binding.directional = directional;
    fake->binding.setting = &fake->setting;
    fake->setting.context = fake;
    fake->setting.row_status = fake_row_status;
}

static void enroll(struct fake *fake, unsigned int is_declared)
{
    enrollments[enrollment_count] = &fake->binding;
    declared_enrollment[enrollment_count] = (unsigned char)is_declared;
    ++enrollment_count;
}

static int initialize(void)
{
    static int ready;
    if (ready) return 1;
    setup(&color, "color", 0);
    color.label = "COLOR";
    color.count = 3;
    color.current = 20;
    color.keys[0] = 10; color.keys[1] = 20; color.keys[2] = 30;
    color.captions[0] = "WARM"; color.captions[1] = "RED"; color.captions[2] = "RAINBOW";
    color.option_names[0] = "warm"; color.option_names[1] = "red"; color.option_names[2] = "rainbow";
    enroll(&color, 0);

    setup(&mode, "mode", 0);
    mode.label = "MODE";
    mode.count = 2;
    mode.current = 0;
    mode.keys[0] = 0; mode.keys[1] = 1;
    mode.captions[0] = "OFF"; mode.captions[1] = "ON";
    mode.option_names[0] = "off"; mode.option_names[1] = "on";
    mode.disabled = 1;
    enroll(&mode, 0);

    setup(&steps, "steps", 1);
    steps.label = "STEPS";
    steps.count = 4;
    steps.current = 2;
    steps.keys[0] = 0; steps.keys[1] = 1; steps.keys[2] = 2; steps.keys[3] = 3;
    steps.captions[0] = "ONE"; steps.captions[1] = "TWO";
    steps.captions[2] = "THREE"; steps.captions[3] = "FOUR";
    steps.option_names[0] = "one"; steps.option_names[1] = "two";
    steps.option_names[2] = "three"; steps.option_names[3] = "four";
    enroll(&steps, 0);

    setup(&declared, "declared", 0);
    declared.label = "DECLARED";
    declared.count = 2;
    declared.keys[0] = 0; declared.keys[1] = 1;
    declared.captions[0] = "A"; declared.captions[1] = "B";
    declared.option_names[0] = "a"; declared.option_names[1] = "b";
    enroll(&declared, 1);

    setup(&run, "run", 0);
    run.label = "RUN";
    run.binding.fn_action = command_run;
    enroll(&run, 0);

    x70_qfn_catalog_boot();
    ready = 1;
    return 1;
}

UTEST(catalog, every_enrollment_has_an_id)
{
    struct FM_Action action;
    ASSERT_EQ(1, initialize());
    EXPECT_EQ(FM_ID_CATALOG_FIRST + 0u, FM_Action_find("color"));
    EXPECT_EQ(FM_ID_CATALOG_FIRST + 1u, FM_Action_find("mode"));
    EXPECT_EQ(FM_ID_CATALOG_FIRST + 2u, FM_Action_find("steps"));
    EXPECT_EQ(FM_ID_CATALOG_FIRST + 4u, FM_Action_find("run"));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find("colour"));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find(""));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find(0));

    ASSERT_EQ(FM_Result_DONE, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), &action));
    EXPECT_EQ(FM_ActionKind_CHOICE, action.kind);
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(20u, action.current);
    EXPECT_EQ(0, strcmp(action.label.utf8, "COLOR"));
    EXPECT_STREQ("color", action.name);
    EXPECT_TRUE(action.enabled);

    ASSERT_EQ(FM_Result_DONE, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 2u, 0), &action));
    EXPECT_EQ(FM_ActionKind_RANGE, action.kind);
    EXPECT_EQ(4, action.count);
    EXPECT_EQ(2u, action.current);

    ASSERT_EQ(FM_Result_DONE, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0), &action));
    EXPECT_EQ(FM_ActionKind_COMMAND, action.kind);
    EXPECT_EQ(0, action.count);
    EXPECT_EQ(FM_ACTION_NONE, action.current);

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 9u, 0), &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_ACTION_NONE, &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST, 0), 0));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(FM_ID_MOD_FIRST, 0), &action));
}

UTEST(catalog, options_read_the_old_record)
{
    struct FM_ActionOption option;
    ASSERT_EQ(1, initialize());

    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), 0, &option));
    EXPECT_EQ(10u, option.key);
    EXPECT_TRUE(option.allowed);
    EXPECT_EQ(0, strcmp(option.caption.utf8, "WARM"));
    EXPECT_EQ(FM_IconKind_ARTWORK, option.artwork.kind);
    EXPECT_EQ(0x1234u, option.artwork.value);
    EXPECT_STREQ("warm", option.name);

    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), 1, &option));
    EXPECT_EQ(20u, option.key);
    EXPECT_EQ(FM_IconKind_NONE, option.artwork.kind);

    /* A negative index counts from the end (FM_Action_getOption). */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(FM_Id_make(FM_ID_CATALOG_FIRST + 2u, 0), -1, &option));
    EXPECT_EQ(3u, option.key);
    EXPECT_EQ(0, strcmp(option.caption.utf8, "FOUR"));
    EXPECT_STREQ("four", option.name);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(FM_Id_make(FM_ID_CATALOG_FIRST + 2u, 0), 4, &option));

    /* The enrollment's row status disables every option. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(FM_Id_make(FM_ID_CATALOG_FIRST + 1u, 0), 1, &option));
    EXPECT_FALSE(option.allowed);
    EXPECT_STREQ("on", option.name);

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0), 0, &option));
}

UTEST(catalog, apply_does_the_old_records_work)
{
    struct FM_Action action;
    ASSERT_EQ(1, initialize());

    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), 30));
    EXPECT_EQ(1, color.applied);
    EXPECT_EQ(30u, color.applied_key);
    EXPECT_EQ(30u, color.current);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), &action));
    EXPECT_EQ(30u, action.current);

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), 99));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), FM_ACTION_NONE));
    EXPECT_EQ(1, color.applied);

    /* Disabled: refused, whatever the option. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_Id_make(FM_ID_CATALOG_FIRST + 1u, 0), 1));

    /* A command takes no option and runs. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0), FM_ACTION_NONE));
    EXPECT_EQ(1, command_runs);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0), 0));
    EXPECT_EQ(1, command_runs);

    /* The old record has no preview to start; ending one is a no-op. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), 20));
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0), FM_ACTION_NONE));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FM_Id_make(FM_ID_CATALOG_FIRST + 9u, 0), FM_ACTION_NONE));
}

/* Finding an option by its key or its saved name reads no option's caption,
 * artwork or availability: a control with many positions looks one up for
 * each of them. */
UTEST(catalog, an_option_is_found_without_reading_the_options)
{
    const FM_ActionId id = FM_Id_make(FM_ID_CATALOG_FIRST + 2u, 0);
    int before;
    ASSERT_EQ(1, initialize());
    before = option_reads;
    EXPECT_EQ(0, FM_Action_optionIndex(id, 0));
    EXPECT_EQ(3, FM_Action_optionIndex(id, 3));
    EXPECT_EQ(-1, FM_Action_optionIndex(id, 4));
    EXPECT_EQ(-1, FM_Action_optionIndex(id, FM_ACTION_NONE));
    EXPECT_EQ(2, FM_Action_optionNamed(id, "three"));
    EXPECT_EQ(-1, FM_Action_optionNamed(id, "five"));
    EXPECT_EQ(-1, FM_Action_optionNamed(id, ""));
    EXPECT_EQ(-1, FM_Action_optionNamed(id, 0));
    EXPECT_EQ(before, option_reads);
    /* A command has no options, and an id the catalog does not serve none. */
    EXPECT_EQ(-1, FM_Action_optionIndex(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0), 0));
    EXPECT_EQ(-1, FM_Action_optionNamed(FM_Id_make(FM_ID_CATALOG_FIRST + 9u, 0), "one"));
}

/* What still reads the enrollment starts from the action's id. */
UTEST(catalog, an_action_names_its_enrollment)
{
    ASSERT_EQ(1, initialize());
    EXPECT_TRUE(x70_qfn_binding_for_action(FM_Id_make(FM_ID_CATALOG_FIRST + 0u, 0)) == &color.binding);
    EXPECT_TRUE(x70_qfn_binding_for_action(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0)) == &run.binding);
    /* A declared action's place in the catalog is not an action. */
    EXPECT_TRUE(x70_qfn_binding_for_action(FM_Id_make(FM_ID_CATALOG_FIRST + 3u, 0)) == 0);
    EXPECT_TRUE(x70_qfn_binding_for_action(FM_Id_make(FM_ID_CATALOG_FIRST + 9u, 0)) == 0);
    EXPECT_TRUE(x70_qfn_binding_for_action(FM_ACTION_NONE) == 0);
}

UTEST(catalog, a_declared_action_has_no_second_id)
{
    struct FM_Action action;
    ASSERT_EQ(1, initialize());
    /* The build wrote the record, so the declared action's own provider
     * answers its name, and the catalog serves nothing for its place. */
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find("declared"));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 3u, 0), &action));
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(FM_Id_make(FM_ID_CATALOG_FIRST + 4u, 0), &action));
    EXPECT_EQ(FM_ActionKind_COMMAND, action.kind);
}

UTEST(catalog, a_later_enrollment_is_served)
{
    ASSERT_EQ(1, initialize());
    if (!late_enrolled) {
        setup(&late, "late", 0);
        late.label = "LATE";
        late.count = 2;
        late.current = 1;
        late.keys[0] = 0; late.keys[1] = 1;
        late.captions[0] = "ZERO"; late.captions[1] = "ONE";
        late.option_names[0] = "zero"; late.option_names[1] = "one";
        enroll(&late, 0);
        late_enrolled = 1;
    }
    EXPECT_EQ(FM_ID_CATALOG_FIRST + 5u, FM_Action_find("late"));
}

UTEST_MAIN();
