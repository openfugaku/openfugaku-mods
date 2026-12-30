/* Action ids and the provider registry: range routing, negative option
 * indexes, and preview/apply dispatch. */
#include "fake_providers.h"
#include "utest.h"

#include <string.h>

static struct FM_FakeActionProvider firstProvider;
static struct FM_FakeActionProvider secondProvider;
static int initialized;

static FM_ActionId firstChoice;
static FM_ActionId firstToggle;
static FM_ActionId firstCommand;
static FM_ActionId secondDisabled;
static FM_ActionId secondCommand;

static int initialize(void)
{
    struct FM_FakeAction *action;
    struct FM_FakeActionProvider *provider;

    if (initialized) return 1;
    FM_FakeActionProvider_init(&firstProvider);
    FM_FakeActionProvider_init(&secondProvider);

    firstChoice = FM_Id_make(100, 0);
    firstToggle = FM_Id_make(150, 7);
    firstCommand = FM_Id_make(160, 0);
    secondDisabled = FM_Id_make(200, 0);
    secondCommand = FM_Id_make(299, 3);

    provider = &firstProvider;
    action = FM_FakeActionProvider_add(provider, firstChoice);
    if (!action) return 0;
    action->action.current = 20;
    action->action.name = "color";
    FM_Fake_text(&action->action.label, "COLOR");
    if (!FM_FakeActionProvider_addOption(provider, action, 10, "WARM", true) ||
        !FM_FakeActionProvider_addOption(provider, action, 20, "RED", true) ||
        !FM_FakeActionProvider_addOption(provider, action, 30, "RAINBOW", true))
        return 0;
    action->options[1].name = "red";
    action->options[2].name = "rainbow";

    action = FM_FakeActionProvider_add(provider, firstToggle);
    if (!action) return 0;
    action->action.kind = FM_ActionKind_TOGGLE;
    action->action.current = 1;
    if (!FM_FakeActionProvider_addOption(provider, action, 0, "OFF", true) ||
        !FM_FakeActionProvider_addOption(provider, action, 1, "ON", true))
        return 0;

    action = FM_FakeActionProvider_add(provider, firstCommand);
    if (!action) return 0;
    action->action.kind = FM_ActionKind_COMMAND;

    provider = &secondProvider;
    action = FM_FakeActionProvider_add(provider, secondDisabled);
    if (!action) return 0;
    action->action.enabled = false;
    if (!FM_FakeActionProvider_addOption(provider, action, 5, "UNAVAILABLE", false))
        return 0;

    action = FM_FakeActionProvider_add(provider, secondCommand);
    if (!action) return 0;
    action->action.kind = FM_ActionKind_COMMAND;
    action->action.name = "check_updates";

    if (FM_Action_registerProvider(&firstProvider.provider, 100, 199) != FM_Result_DONE ||
        FM_Action_registerProvider(&secondProvider.provider, 200, 299) != FM_Result_DONE)
        return 0;
    initialized = 1;
    return 1;
}

UTEST(action_registry, providers_without_enumeration_are_skipped)
{
    ASSERT_TRUE(initialize());
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_FN));
}

UTEST(actions, ids_and_ranges)
{
    struct FM_Action action;

    ASSERT_EQ(1, initialize());
    EXPECT_EQ(0x1234u, FM_Id_number(FM_Id_make(0x1234, 0xabcd)));
    EXPECT_EQ(0xabcdu, FM_Id_item(FM_Id_make(0x1234, 0xabcd)));
    EXPECT_EQ(0xabcd1234u, FM_Id_make(0x1234, 0xabcd));

    ASSERT_EQ(FM_Result_DONE, FM_Action_get(firstChoice, &action));
    EXPECT_EQ(FM_ActionKind_CHOICE, action.kind);
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(20u, action.current);
    EXPECT_EQ(0, strcmp(action.label.utf8, "COLOR"));

    ASSERT_EQ(FM_Result_DONE, FM_Action_get(firstToggle, &action));
    EXPECT_EQ(FM_ActionKind_TOGGLE, action.kind);
    EXPECT_EQ(2, action.count);

    ASSERT_EQ(FM_Result_DONE, FM_Action_get(secondDisabled, &action));
    EXPECT_EQ(false, action.enabled);

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(99, 0), &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(300, 0), &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_ACTION_NONE, &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(firstChoice, 0));

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_registerProvider(&firstProvider.provider, 199, 200));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_registerProvider(&firstProvider.provider, 300, 299));
}

static FM_ActionId enabledId;
static bool enabledNow;
static bool enabledOnly(void *self, FM_ActionId id)
{
    enabledId = id;
    return self == &secondProvider && enabledNow;
}

UTEST(actions, availability_uses_the_provider_and_reads_live_state)
{
    ASSERT_TRUE(initialize());
    EXPECT_TRUE(FM_Action_isEnabled(firstChoice));
    EXPECT_FALSE(FM_Action_isEnabled(secondDisabled));
    EXPECT_FALSE(FM_Action_isEnabled(FM_ACTION_NONE));
    EXPECT_FALSE(FM_Action_isEnabled(FM_Id_make(50, 0)));
    EXPECT_FALSE(FM_Action_isEnabled(FM_Id_make(101, 0)));
    secondProvider.provider.isEnabled = enabledOnly;
    enabledNow = true;
    EXPECT_TRUE(FM_Action_isEnabled(secondDisabled));
    EXPECT_EQ(secondDisabled, enabledId);
    enabledNow = false;
    EXPECT_FALSE(FM_Action_isEnabled(secondDisabled));
    /* A different provider still supplies its full description. */
    EXPECT_TRUE(FM_Action_isEnabled(firstChoice));
    secondProvider.provider.isEnabled = 0;
}

/* A saved name finds its action again, whichever provider serves it. */
UTEST(actions, an_action_is_found_by_its_name)
{
    struct FM_Action action;
    ASSERT_EQ(1, initialize());
    EXPECT_EQ(firstChoice, FM_Action_find("color"));
    EXPECT_EQ(secondCommand, FM_Action_find("check_updates"));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find("colour"));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find(""));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find(0));
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(firstChoice, &action));
    EXPECT_STREQ("color", action.name);
    /* An action without a name is not found by one. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(firstToggle, &action));
    EXPECT_TRUE(action.name == 0);
}

static int answersSeven(void *self, FM_ActionId id, uint32_t key)
{
    return 7;
}

/* An option is found by its key and by its saved name. A provider that does
 * not answer has each option read in turn. */
UTEST(actions, an_option_is_found_by_key_and_by_saved_name)
{
    ASSERT_EQ(1, initialize());
    EXPECT_EQ(0, FM_Action_optionIndex(firstChoice, 10));
    EXPECT_EQ(2, FM_Action_optionIndex(firstChoice, 30));
    EXPECT_EQ(-1, FM_Action_optionIndex(firstChoice, 40));
    EXPECT_EQ(-1, FM_Action_optionIndex(firstCommand, 0));
    EXPECT_EQ(-1, FM_Action_optionIndex(FM_Id_make(50, 0), 10));
    EXPECT_EQ(-1, FM_Action_optionIndex(FM_ACTION_NONE, 10));

    EXPECT_EQ(1, FM_Action_optionNamed(firstChoice, "red"));
    EXPECT_EQ(2, FM_Action_optionNamed(firstChoice, "rainbow"));
    /* An option without a saved name is not found by one. */
    EXPECT_EQ(-1, FM_Action_optionNamed(firstChoice, "WARM"));
    EXPECT_EQ(-1, FM_Action_optionNamed(firstChoice, ""));
    EXPECT_EQ(-1, FM_Action_optionNamed(firstChoice, 0));
    EXPECT_EQ(-1, FM_Action_optionNamed(FM_Id_make(50, 0), "red"));

    /* A provider that can find an option answers itself. */
    secondProvider.provider.optionIndex = answersSeven;
    EXPECT_EQ(7, FM_Action_optionIndex(secondDisabled, 5));
    secondProvider.provider.optionIndex = 0;
    EXPECT_EQ(0, FM_Action_optionIndex(secondDisabled, 5));
}

UTEST(actions, negative_option_index)
{
    struct FM_ActionOption option;

    ASSERT_EQ(1, initialize());
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(firstChoice, -1, &option));
    EXPECT_EQ(30u, option.key);
    EXPECT_EQ(0, strcmp(option.caption.utf8, "RAINBOW"));
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(firstChoice, -2, &option));
    EXPECT_EQ(20u, option.key);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(firstChoice, -3, &option));
    EXPECT_EQ(10u, option.key);

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(firstChoice, -4, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(firstChoice, 3, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(firstCommand, -1, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(firstChoice, 0, 0));
}

UTEST(actions, preview_and_apply_follow_the_range)
{
    ASSERT_EQ(1, initialize());
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(firstChoice, 20));
    EXPECT_EQ(1, firstProvider.preview_count);
    EXPECT_EQ(firstChoice, firstProvider.last_preview_id);
    EXPECT_EQ(20u, firstProvider.last_preview_key);

    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(firstCommand, FM_ACTION_NONE));
    EXPECT_EQ(1, firstProvider.apply_count);
    EXPECT_EQ(firstCommand, firstProvider.last_apply_id);
    EXPECT_EQ(FM_ACTION_NONE, firstProvider.last_apply_key);

    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(secondCommand, FM_ACTION_NONE));
    EXPECT_EQ(1, secondProvider.apply_count);
    EXPECT_EQ(secondCommand, secondProvider.last_apply_id);

    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(secondDisabled, 5));
    EXPECT_EQ(0, secondProvider.preview_count);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_Id_make(50, 0), 0));
}

UTEST_MAIN();
