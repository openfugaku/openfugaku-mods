/* Linked actions with the table the build would write. */
#include "fm_action_declare.h"
#include "fm_action_artwork.h"
#include "utest.h"
#include <string.h>
#include <time.h>

static volatile int color = 1;
static int changes, lastChange, runs, locked, emitted;
static uint32_t ranFor;

static void colorChanged(uint32_t item, int value) { (void)item; ++changes; lastChange = value; }
static void runCheck(uint32_t item) { ++runs; ranFor = item; }
static int unlocked(uint32_t item) { (void)item; return !locked; }

void FM_MenuChanged_emit(void) { ++emitted; }

/* lib/settings: an apply asks for the action's settings file to be saved. */
struct x70_settings_file { int unused; };
struct FM_NativeSettingsTicket;
static struct x70_settings_file settings;
static const struct x70_settings_file *marked;
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket) { (void)ticket; marked = file; }

/* Options known only while running: keys 40 and 41, the second not allowed. */
static volatile int recipe = 41;
static int running, recipeOptionReads;
static int recipeCount(uint32_t item) { (void)item; return 2; }
static char recipeInitial = 'A';
static void recipeOption(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    ++recipeOptionReads;
    out->key = 40u + (uint32_t)index;
    out->allowed = index == 0;
    out->caption.utf8[0] = (char)(recipeInitial + index);
    out->name = index ? "second" : "first";
    if (!index) {
        out->artwork = (struct FM_Icon){FM_IconKind_GLYPH, 20};
        out->q_artwork = (struct FM_Icon){FM_IconKind_ARTWORK, 21};
    }
}
static int isRunning(uint32_t item) { (void)item; return running; }
static int recipePreviews, recipeEnds;
static enum FM_Result recipePreview(uint32_t item, int value)
{ (void)item; (void)value; ++recipePreviews; return FM_Result_DONE; }
static void recipePreviewEnd(uint32_t item) { (void)item; ++recipeEnds; }

static const struct FM_ActionChoiceDeclaration colorChoices[] = {
    {"WARM", 5}, {"RED", 1, 0, "red"}, {"RAINBOW", 9},
};
FM_ACTION(color, .label = "COLOR", .value = &color, FM_CHOICES(colorChoices),
          .changed = colorChanged, .enabled = unlocked, .assign = FM_ASSIGN_FN);
FM_ACTION(check, .label = "CHECK FOR UPDATES", .name = "check_updates", .run = runCheck,
          .assign = FM_ASSIGN_FN | FM_ASSIGN_CONTROL);
FM_ACTION(recipe, .label = "RECIPE", .value = &recipe, .count = recipeCount,
          .option = recipeOption, .busy = isRunning, .settings = &settings,
          .preview = recipePreview, .preview_end = recipePreviewEnd,
          .kind = FM_ActionKind_TOGGLE, .assign = FM_ASSIGN_Q | FM_ASSIGN_CONTROL);

/* A value each item keeps for itself: a rating per file. File 2 is locked. */
static int ratings[3] = {0, 1, 2};
static int rating(uint32_t item) { return ratings[item]; }
static enum FM_Result rate(uint32_t item, int value)
{
    if (item == 2) return FM_Result_REJECTED;
    ratings[item] = value;
    return FM_Result_DONE;
}
/* A value that previews while its picker is open: it shows a film and takes
 * it back when the picker closes or applies one. */
static volatile int film;
static int filmChanges, filmPreviews, filmEnds, filmShown, filmPreviewValue, filmAtEnd;
static uint32_t filmPreviewFor, filmEndFor;
static int refusePreview;
static void filmChanged(uint32_t item, int value)
{ (void)item; ++filmChanges; }
static enum FM_Result filmPreview(uint32_t item, int value)
{
    if (refusePreview) return FM_Result_REJECTED;
    ++filmPreviews;
    filmPreviewFor = item;
    filmPreviewValue = value;
    filmShown = value;
    return FM_Result_DONE;
}
static void filmPreviewEnd(uint32_t item) { ++filmEnds; filmEndFor = item; filmAtEnd = film; filmShown = -1; }
static const struct FM_ActionChoiceDeclaration filmChoices[] = {{"PROVIA", 0}, {"VELVIA", 1}, {"ASTIA", 2}};

static const struct FM_ActionChoiceDeclaration ratingChoices[] = {{"NONE", 0}, {"GOOD", 1}, {"BEST", 2}};
FM_ACTION(rating, .label = "RATING", .read = rating, .write = rate, FM_CHOICES(ratingChoices));
FM_ACTION(film, .label = "FILM", .value = &film, FM_CHOICES(filmChoices),
          .changed = filmChanged, .preview = filmPreview, .preview_end = filmPreviewEnd,
          .settings = &settings, .enabled = unlocked);

/* A computed list that says the most options it ever lists: five are counted,
 * three are listed and no more. */
static int limitedOptionReads;
static int limitedCount(uint32_t item) { (void)item; return 5; }
static void limitedOption(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    ++limitedOptionReads;
    out->key = (uint32_t)index;
    out->allowed = 1;
}
FM_ACTION(limited, .label = "LIMITED", .read = rating, .write = rate,
          .count = limitedCount, .option = limitedOption, .option_limit = 2 + 1);

/* A value that belongs to one conversion session while it lasts. */
static uint64_t session;
static uint64_t liveSession(void) { return session; }
static volatile int pushed;
FM_ACTION(push, .label = "PUSH", .value = &pushed, FM_CHOICES(ratingChoices),
          .instance = liveSession);

/* A fixture with exactly the bounds the mod linker publishes, including
 * a compiled-out declaration and pictures the computed option overrides. */
const struct FM_ActionArtworkDeclaration __fm_action_artwork_start[] = {
    {0, 0, FM_ARTWORK_MENU, 999},
    {&FM_actionDecl_color, 0, FM_ARTWORK_MENU, 10},
    {&FM_actionDecl_color, 0, FM_ARTWORK_Q, 11},
    {&FM_actionDecl_color, "red", FM_ARTWORK_MENU, 12},
    {&FM_actionDecl_color, "red", FM_ARTWORK_Q, 13},
    {&FM_actionDecl_recipe, 0, FM_ARTWORK_MENU, 14},
    {&FM_actionDecl_recipe, "first", FM_ARTWORK_MENU, 15},
    {&FM_actionDecl_recipe, "first", FM_ARTWORK_Q, 16},
    {&FM_actionDecl_recipe, "second", FM_ARTWORK_MENU, 17},
    {&FM_actionDecl_recipe, "second", FM_ARTWORK_Q, 18},
    {&FM_actionDecl_color, "WARM", FM_ARTWORK_Q, 19},
    {&FM_actionDecl_color, 0, FM_ARTWORK_Q_BADGE, 20},
};
#define FM_STRINGIFY_(value) #value
#define FM_STRINGIFY(value) FM_STRINGIFY_(value)
#define FM_LINK_NAME(name) FM_STRINGIFY(__USER_LABEL_PREFIX__) name
/* Two pointers and two words per entry, on both host and ARM. */
__asm__(".globl " FM_LINK_NAME("__fm_action_artwork_end") "\n"
        FM_LINK_NAME("__fm_action_artwork_end") " = "
        FM_LINK_NAME("__fm_action_artwork_start") " + (12 * (2 * "
        FM_STRINGIFY(__SIZEOF_POINTER__) " + 8))");

const struct FM_ActionDecl *const FM_modActions[] = {
    &FM_actionDecl_color, &FM_actionDecl_check, &FM_actionDecl_recipe, &FM_actionDecl_rating,
    &FM_actionDecl_film, &FM_actionDecl_limited, &FM_actionDecl_push,
};
const uint16_t FM_modActionCount = 7;
const char *const FM_modActionNames[] = {"color", "check", "recipe", "rating", "film", "limited", "push"};
#define RATING(item) FM_Id_make(FM_ID_MOD_FIRST + 3, item)
#define RECIPE FM_Id_make(FM_ID_MOD_FIRST + 2, 0)
#define FILM(item) FM_Id_make(FM_ID_MOD_FIRST + 4, item)
#define LIMITED FM_Id_make(FM_ID_MOD_FIRST + 5, 0)
#define PUSH FM_Id_make(FM_ID_MOD_FIRST + 6, 0)

#define COLOR FM_Id_make(FM_ID_MOD_FIRST, 0)
#define CHECK FM_Id_make(FM_ID_MOD_FIRST + 1, 0)

/* The translated text the language pack gives COLOR, as fm_text_pack.c
 * answers it, while `translating`: its label, its short label and the
 * caption of RED. */
static int translating;
const char *FM_Text_translated(enum FM_TextField field, unsigned int index)
{
    if (!translating || index != 0) return 0;
    return field == FM_TEXT_LABEL ? "\351\242\234\350\211\262" : field == FM_TEXT_SHORT_LABEL ? "C" : 0;
}
const char *FM_Text_choice(unsigned int action, unsigned int choice)
{
    return translating && action == 0 && choice == 1 ? "\347\272\242" : 0;
}
/* Runtime text, as fm_text_pack.c answers it: RECIPE's computed caption "A". */
const char *FM_Text_runtime(const char *english)
{
    return translating && !strcmp(english, "A") ? "\347\224\262" : english;
}

/* One assignable command on each side of the linked action range. */
static enum FM_Result commandGet(void *self, FM_ActionId id, struct FM_Action *out)
{
    *out = (struct FM_Action){.kind = FM_ActionKind_COMMAND, .assign = FM_ASSIGN_FN};
    return FM_Result_DONE;
}

static enum FM_Result noOption(void *self, FM_ActionId id, int index, struct FM_ActionOption *out)
{
    return FM_Result_REJECTED;
}

static enum FM_Result refuseCommand(void *self, FM_ActionId id, uint32_t key)
{
    return FM_Result_REJECTED;
}

static FM_ActionId findCommand(void *self, const char *name)
{
    return !strcmp(name, "rating") ? FM_Id_make(*(const uint16_t *)self, 0) : FM_ACTION_NONE;
}

static FM_ActionId nextCommand(void *self, FM_ActionId after, unsigned int assign)
{
    uint16_t number = *(const uint16_t *)self;
    if (!(assign & FM_ASSIGN_FN) || (after != FM_ACTION_NONE && FM_Id_number(after) >= number))
        return FM_ACTION_NONE;
    return FM_Id_make(number, 0);
}

UTEST(mod_action, enumerate_assignable_declarations)
{
    struct FM_Action action;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(CHECK, &action));
    EXPECT_EQ(FM_ASSIGN_FN | FM_ASSIGN_CONTROL, action.assign);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(FILM(0), &action));
    EXPECT_EQ(0u, action.assign);
    EXPECT_EQ(COLOR, FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_FN));
    EXPECT_EQ(CHECK, FM_Action_nextAssignable(COLOR, FM_ASSIGN_FN));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(CHECK, FM_ASSIGN_FN));
    EXPECT_EQ(RECIPE, FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_Q));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(RECIPE, FM_ASSIGN_Q));
    EXPECT_EQ(CHECK, FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_CONTROL));
    EXPECT_EQ(RECIPE, FM_Action_nextAssignable(CHECK, FM_ASSIGN_CONTROL));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(RECIPE, FM_ASSIGN_CONTROL));
    EXPECT_EQ(COLOR, FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_FN | FM_ASSIGN_Q));
    EXPECT_EQ(RECIPE, FM_Action_nextAssignable(CHECK, FM_ASSIGN_FN | FM_ASSIGN_Q));
    EXPECT_EQ(CHECK, FM_Action_nextAssignable(FM_Id_make(FM_ID_MOD_FIRST, 9), FM_ASSIGN_FN));
    EXPECT_EQ(COLOR, FM_Action_nextAssignable(FM_Id_make(FM_ID_STOCK_MENU_FIRST, 0), FM_ASSIGN_FN));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(FM_Id_make(FM_ID_MOD_LAST, 0), FM_ASSIGN_FN));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(FM_ACTION_NONE, 0));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(FM_ACTION_NONE, 8));

    static uint16_t low = FM_ID_CATALOG_LAST, high = FM_ID_FOCAL_FN_PICKER;
    static struct FM_ActionProvider catalog = {
        .get = commandGet, .getOption = noOption, .preview = refuseCommand, .apply = refuseCommand,
        .self = &low, .next = nextCommand,
    };
    static struct FM_ActionProvider picker;
    picker = catalog;
    picker.self = &high;
    catalog.find = findCommand;
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_registerProvider(&catalog, low, FM_ID_MOD_FIRST));
    /* Register in reverse order so iteration has to merge all three sources. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_registerProvider(&picker, high, high));
    ASSERT_EQ(FM_Result_DONE, FM_Action_registerProvider(&catalog, low, low));
    EXPECT_EQ(FM_Id_make(low, 0), FM_Action_find("rating"));
    EXPECT_EQ(COLOR, FM_Action_find("color"));
    EXPECT_EQ(FM_Id_make(low, 0), FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_FN));
    EXPECT_EQ(COLOR, FM_Action_nextAssignable(FM_Id_make(low, 0), FM_ASSIGN_FN));
    EXPECT_EQ(CHECK, FM_Action_nextAssignable(COLOR, FM_ASSIGN_FN));
    EXPECT_EQ(FM_Id_make(high, 0), FM_Action_nextAssignable(CHECK, FM_ASSIGN_FN));
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_nextAssignable(FM_Id_make(high, 0), FM_ASSIGN_FN));
}

UTEST(mod_action, artwork_lookup_cost)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    const unsigned int pages = 10000;
    unsigned int page, tile;
    clock_t started;
    started = clock();
    for (page = 0; page < pages; ++page)
        for (tile = 0; tile < 16; ++tile) {
            (void)FM_Action_get(COLOR, &action);
            (void)FM_Action_getOption(COLOR, 1, &option);
        }
    printf("Artwork lookup: %.3f us per 16-tile page (host CPU, 11 entries)\n",
           1000000.0 * (clock() - started) / CLOCKS_PER_SEC / pages);
    EXPECT_EQ(13u, option.q_artwork.value);
}

UTEST(mod_action, action_and_option_artwork)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_EQ(FM_IconKind_ARTWORK, action.icon.kind);
    EXPECT_EQ(10u, action.icon.value);
    EXPECT_EQ(11u, action.q_icon.value);
    EXPECT_EQ(20u, action.q_badge.value);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 1, &option));
    EXPECT_EQ(12u, option.artwork.value);
    EXPECT_EQ(13u, option.q_artwork.value);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 0, &option));
    EXPECT_EQ(19u, option.q_artwork.value); /* saved name falls back to caption */
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RECIPE, &action));
    EXPECT_EQ(14u, action.icon.value);
    EXPECT_EQ(14u, action.q_icon.value); /* no separate Q icon */
    EXPECT_EQ(FM_IconKind_NONE, action.q_badge.kind);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(RECIPE, 0, &option));
    EXPECT_EQ(FM_IconKind_GLYPH, option.artwork.kind);
    EXPECT_EQ(20u, option.artwork.value);
    EXPECT_EQ(21u, option.q_artwork.value); /* computed pictures win */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(RECIPE, 1, &option));
    EXPECT_EQ(17u, option.artwork.value);
    EXPECT_EQ(18u, option.q_artwork.value); /* empty computed pictures filled */
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(CHECK, &action));
    EXPECT_EQ(FM_IconKind_NONE, action.icon.kind);
    EXPECT_EQ(FM_IconKind_NONE, action.q_icon.kind);
}

UTEST(mod_action, describing_reads_no_state)
{
    struct FM_Action action;
    ASSERT_EQ(FM_Result_DONE, FM_Action_describe(COLOR, &action));
    EXPECT_EQ(FM_ActionKind_CHOICE, action.kind);
    EXPECT_STREQ("COLOR", action.label.utf8);
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(FM_ACTION_NONE, action.current);
    EXPECT_FALSE(action.enabled);
    EXPECT_FALSE(action.busy);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_describe(COLOR, 0));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_describe(FM_ACTION_NONE, &action));
}

/* Reading an option writes its caption, artwork and state: a menu that looks
 * for the current one must not read every option before it. */
UTEST(mod_action, an_option_whose_key_is_its_place_is_found_in_one_read)
{
    limitedOptionReads = 0;
    EXPECT_EQ(2, FM_Action_optionIndex(LIMITED, 2));
    EXPECT_EQ(1, limitedOptionReads);
    EXPECT_EQ(-1, FM_Action_optionIndex(LIMITED, 3));
}

UTEST(mod_action, a_choice_reads_and_writes_the_mods_variable)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_EQ(FM_ActionKind_CHOICE, action.kind);
    EXPECT_TRUE(action.enabled);
    EXPECT_EQ(3, action.count);
    EXPECT_EQ(1u, action.current);          /* the choice whose value is 1 */
    EXPECT_STREQ("COLOR", action.label.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, -1, &option));
    EXPECT_EQ(2u, option.key);
    EXPECT_STREQ("RAINBOW", option.caption.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, -3, &option));
    EXPECT_EQ(0u, option.key);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(COLOR, -4, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(COLOR, 3, &option));

    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(COLOR, 2));
    EXPECT_EQ(9, color);
    EXPECT_EQ(1, changes);
    EXPECT_EQ(9, lastChange);
    EXPECT_EQ(1, emitted);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(COLOR, 3));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(COLOR, FM_ACTION_NONE));
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(COLOR, FM_ACTION_NONE));

    /* A value that is none of the choices reads as no current choice. */
    color = 77;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_EQ(FM_ACTION_NONE, action.current);

    locked = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_FALSE(action.enabled);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(COLOR, 0));
    EXPECT_EQ(77, color);
    locked = 0;
}

/* A declared action is known by the name it is declared with, or by the one
 * it gives; an option by the name its choice gives. */
UTEST(mod_action, actions_and_options_have_saved_names)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_STREQ("color", action.name);
    EXPECT_EQ(COLOR, FM_Action_find("color"));
    EXPECT_STREQ("color", FM_Action_name(COLOR));
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(CHECK, &action));
    EXPECT_STREQ("check_updates", action.name);
    EXPECT_EQ(CHECK, FM_Action_find("check_updates"));
    EXPECT_STREQ("check_updates", FM_Action_name(CHECK));
    EXPECT_TRUE(FM_Action_name(FM_ACTION_NONE) == 0);
    EXPECT_TRUE(FM_Action_name(FM_Id_make(FM_ID_MOD_FIRST + 7, 0)) == 0);
    EXPECT_EQ(FM_ACTION_NONE, FM_Action_find("check"));
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 1, &option));
    EXPECT_STREQ("red", option.name);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 0, &option));
    EXPECT_TRUE(option.name == 0);
}

UTEST(mod_action, a_command_runs_when_applied)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(CHECK, &action));
    EXPECT_EQ(FM_ActionKind_COMMAND, action.kind);
    EXPECT_EQ(0, action.count);
    EXPECT_EQ(FM_ACTION_NONE, action.current);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(CHECK, 0, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(CHECK, -1, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(CHECK, 0));
    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(CHECK, FM_ACTION_NONE));
    EXPECT_EQ(1, runs);
    EXPECT_EQ(0u, ranFor);
    /* The same command for one item of a list computed while the camera
     * runs: its function is told which item. */
    EXPECT_EQ(FM_Result_DONE,
              FM_Action_apply(FM_Id_make(FM_ID_MOD_FIRST + 1, 7), FM_ACTION_NONE));
    EXPECT_EQ(2, runs);
    EXPECT_EQ(7u, ranFor);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(FM_ID_MOD_FIRST + 7, 0), &action));
    /* Empty runtime ranges and the sentinel cannot reach a declaration. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_Id_make(42, 7), &action));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_Id_make(42, 7), FM_ACTION_NONE));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_get(FM_ACTION_NONE, &action));
}

UTEST(mod_action, options_can_be_computed_while_running)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    running = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RECIPE, &action));
    EXPECT_EQ(FM_ActionKind_TOGGLE, action.kind);
    EXPECT_TRUE(action.busy);
    EXPECT_EQ(2, action.count);
    EXPECT_EQ(41u, action.current);         /* the variable holds the option's key */
    running = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(RECIPE, 1, &option));
    EXPECT_EQ(41u, option.key);
    EXPECT_FALSE(option.allowed);
    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(RECIPE, 40));
    EXPECT_EQ(40, recipe);
    EXPECT_TRUE(marked == &settings);       /* its settings file needs a save */
    /* An option that cannot be chosen now, and a key that is no option. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(RECIPE, 41));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(RECIPE, 0));
    EXPECT_EQ(40, recipe);
}

/* What a picker keeps of the list it shows says whether the action still
 * lists it: a fixed list always does, a computed one while its options are
 * the same, and one instance's only while that instance lasts. */
UTEST(mod_action, a_reading_ends_with_its_options_or_its_instance)
{
    struct FM_ActionReading shown = FM_Action_reading(COLOR);
    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(COLOR, 0));
    EXPECT_TRUE(FM_Action_isCurrent(&shown));

    shown = FM_Action_reading(RECIPE);
    EXPECT_TRUE(FM_Action_isCurrent(&shown));
    recipeInitial = 'C';                    /* as many options, other names */
    EXPECT_FALSE(FM_Action_isCurrent(&shown));
    shown = FM_Action_reading(RECIPE);
    EXPECT_TRUE(FM_Action_isCurrent(&shown));
    recipeInitial = 'A';

    session = 7;
    shown = FM_Action_reading(PUSH);
    EXPECT_EQ(7u, shown.instance);
    EXPECT_TRUE(FM_Action_isCurrent(&shown));
    session = 8;                            /* another file is open */
    EXPECT_FALSE(FM_Action_isCurrent(&shown));
    session = 0;                            /* none is */
    EXPECT_FALSE(FM_Action_isCurrent(&shown));
    shown = FM_Action_reading(PUSH);
    EXPECT_FALSE(FM_Action_isCurrent(&shown));

    shown = FM_Action_reading(FM_ACTION_NONE);
    EXPECT_FALSE(FM_Action_isCurrent(&shown));
}

UTEST(mod_action, each_item_keeps_its_own_value)
{
    struct FM_Action action;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RATING(0), &action));
    EXPECT_EQ(0u, action.current);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RATING(1), &action));
    EXPECT_EQ(1u, action.current);
    /* Changing one item's value leaves the others'. */
    emitted = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(RATING(0), 2));
    EXPECT_EQ(2, ratings[0]);
    EXPECT_EQ(1, ratings[1]);
    EXPECT_EQ(1, emitted);
    /* The mod refuses a value for an item: nothing changed, nothing announced. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(RATING(2), 0));
    EXPECT_EQ(2, ratings[2]);
    EXPECT_EQ(1, emitted);
}

UTEST(mod_action, an_option_previews_until_an_apply)
{
    film = 0;
    filmPreviews = filmEnds = filmChanges = 0;
    marked = 0;
    /* The option shows with the value an apply would write: nothing is
     * committed and nothing needs saving. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(FILM(0), 2));
    EXPECT_EQ(1, filmPreviews);
    EXPECT_EQ(2, filmPreviewValue);
    EXPECT_EQ(0u, filmPreviewFor);
    EXPECT_EQ(2, filmShown);
    EXPECT_EQ(0, film);
    EXPECT_EQ(0, filmChanges);
    EXPECT_TRUE(marked == 0);
    /* Applying stores the value, then ends the preview: one left running would
     * hide every later change of the value. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_apply(FILM(0), 2));
    EXPECT_EQ(2, film);
    EXPECT_EQ(1, filmChanges);
    EXPECT_EQ(1, filmEnds);
    EXPECT_EQ(2, filmAtEnd);
    EXPECT_EQ(-1, filmShown);
    /* Ending a preview that is no longer running calls nothing. */
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(FILM(0), FM_ACTION_NONE));
    EXPECT_EQ(1, filmEnds);
}

UTEST(mod_action, ending_a_preview_takes_the_option_back)
{
    film = 1;
    filmPreviews = filmEnds = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(FILM(3), 0));
    EXPECT_EQ(0, filmShown);
    /* Ending asks for the item the preview was for, and leaves the committed
     * value alone. */
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(FILM(3), FM_ACTION_NONE));
    EXPECT_EQ(1, filmEnds);
    EXPECT_EQ(3u, filmEndFor);
    EXPECT_EQ(-1, filmShown);
    EXPECT_EQ(1, film);
}

UTEST(mod_action, a_preview_that_cannot_be_shown_is_refused)
{
    filmPreviews = filmEnds = recipePreviews = 0;
    /* No such option, and none at all in a command. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FILM(0), 3));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FILM(0), 7));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(CHECK, 0));
    /* A declared action that has no preview. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(COLOR, 0));
    /* An option the action lists but cannot be chosen now. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(RECIPE, 41));
    EXPECT_EQ(0, recipePreviews);
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(RECIPE, 40));
    EXPECT_EQ(1, recipePreviews);
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(RECIPE, FM_ACTION_NONE));
    /* A disabled action. */
    locked = 1;
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FILM(0), 0));
    locked = 0;
    /* An id this provider does not serve, preview and end alike. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FM_Id_make(FM_ID_MOD_FIRST + 7, 0), 0));
    EXPECT_EQ(FM_Result_REJECTED,
              FM_Action_preview(FM_Id_make(FM_ID_MOD_FIRST + 7, 0), FM_ACTION_NONE));
    EXPECT_EQ(0, filmPreviews);
}

UTEST(mod_action, one_preview_runs_at_a_time)
{
    filmPreviews = filmEnds = recipePreviews = recipeEnds = 0;
    /* Another option of the same action takes over. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(FILM(1), 0));
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(FILM(1), 2));
    EXPECT_EQ(2, filmPreviews);
    EXPECT_EQ(1, filmEnds);
    EXPECT_EQ(1u, filmEndFor);
    EXPECT_EQ(2, filmShown);
    /* Another action's preview ends it too. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(RECIPE, 40));
    EXPECT_EQ(2, filmEnds);
    EXPECT_EQ(1, recipePreviews);
    /* Ending names an action, but the one that started the preview is told. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_preview(FILM(2), FM_ACTION_NONE));
    EXPECT_EQ(1, recipeEnds);
    EXPECT_EQ(2, filmEnds);
    /* The mod declining to show an option leaves none running. */
    refusePreview = 1;
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_preview(FILM(1), 0));
    refusePreview = 0;
    EXPECT_EQ(2, filmEnds);
    EXPECT_EQ(FM_Result_DONE, FM_Action_preview(FILM(1), FM_ACTION_NONE));
    EXPECT_EQ(2, filmEnds);
}

UTEST(mod_action, a_computed_list_lists_no_more_than_its_option_limit)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    /* Its count function says five; the declared limit is three, and the
     * provider refuses to list, choose or apply an option past it. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(LIMITED, &action));
    EXPECT_EQ(3, action.count);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(LIMITED, 2, &option));
    EXPECT_EQ(2u, option.key);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(LIMITED, -1, &option));
    EXPECT_EQ(2u, option.key);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(LIMITED, -4, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(LIMITED, 3, &option));
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(LIMITED, 3));
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(LIMITED, 2));
}

UTEST(mod_action, computed_current_checks_its_index_without_reading_preceding_options)
{
    struct FM_Action action;
    const int beforeRating = ratings[0], beforeRecipe = recipe;
    ratings[0] = 2;
    limitedOptionReads = 0;
    EXPECT_STREQ("limited", FM_Action_name(LIMITED));
    EXPECT_EQ(0, limitedOptionReads);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(LIMITED, &action));
    EXPECT_EQ(2u, action.current);
    EXPECT_EQ(1, limitedOptionReads);
    ratings[0] = 99;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(LIMITED, &action));
    EXPECT_EQ(FM_ACTION_NONE, action.current);
    recipe = 41;
    recipeOptionReads = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RECIPE, &action));
    EXPECT_EQ(41u, action.current);
    EXPECT_EQ(2, recipeOptionReads); /* Non-index keys retain the full search. */
    recipe = 42;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RECIPE, &action));
    EXPECT_EQ(FM_ACTION_NONE, action.current);
    ratings[0] = beforeRating;
    recipe = beforeRecipe;
}

UTEST_MAIN();

UTEST(mod_action, declared_text_shows_in_the_cameras_locale)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    translating = 1;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_STREQ("\351\242\234\350\211\262", action.label.utf8);
    EXPECT_STREQ("C", action.short_label);
    /* A translated caption; the name saved settings know it by stays. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 1, &option));
    EXPECT_STREQ("\347\272\242", option.caption.utf8);
    EXPECT_STREQ("red", option.name);
    /* Text the catalog does not translate shows in English. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 0, &option));
    EXPECT_STREQ("WARM", option.caption.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(CHECK, &action));
    EXPECT_STREQ("CHECK FOR UPDATES", action.label.utf8);
    /* A computed caption is runtime text: "A" is translated, "B" is not, and
     * the key and name stay. */
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(RECIPE, 0, &option));
    EXPECT_STREQ("\347\224\262", option.caption.utf8);
    EXPECT_EQ(40u, option.key);
    EXPECT_STREQ("first", option.name);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(RECIPE, 1, &option));
    EXPECT_STREQ("B", option.caption.utf8);
    translating = 0;
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(COLOR, &action));
    EXPECT_STREQ("COLOR", action.label.utf8);
    EXPECT_TRUE(action.short_label == 0);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(COLOR, 1, &option));
    EXPECT_STREQ("RED", option.caption.utf8);
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(RECIPE, 0, &option));
    EXPECT_STREQ("A", option.caption.utf8);
}
