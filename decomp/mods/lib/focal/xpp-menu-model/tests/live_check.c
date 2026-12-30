/* Host checks for a live picker's applied choice (live.c) against a stock that stores a film
 * and its filter groups as the X-Processor 4 appliers do: a group's row takes the filter the
 * group remembers, and a filter's row stores that filter and the film. The picker learns what
 * a group held only from what the parent row took, never from a setting of its own choosing:
 * stock keeps the remembered filters in properties that differ by record mode. */
#include "focal_xpp_menu_model.h"
#include "utest.h"

enum { FILM = 0x446, ACROS = 0x447, MONO = 0x448, ACROS_ROW = 0x12, MONO_ROW = 0x07 };
enum { PROVIA, ETERNA, ACROS_STD, ACROS_YE, ACROS_R, ACROS_G, MONO_STD, MONO_YE, MONO_R, MONO_G,
       SEPIA, CHOICES };

static struct Focalized_XppChoice rows[CHOICES] = {
    [PROVIA] = {.key = 0x00, .property = FILM, .allowed = 1},
    [ETERNA] = {.key = 0x10, .property = FILM, .allowed = 1},
    [ACROS_STD] = {.key = 0x13, .property = ACROS, .parent_key = ACROS_ROW, .allowed = 1},
    [ACROS_YE] = {.key = 0x15, .property = ACROS, .parent_key = ACROS_ROW, .allowed = 1},
    [ACROS_R] = {.key = 0x14, .property = ACROS, .parent_key = ACROS_ROW, .allowed = 1},
    [ACROS_G] = {.key = 0x16, .property = ACROS, .parent_key = ACROS_ROW, .allowed = 1},
    [MONO_STD] = {.key = 0x08, .property = MONO, .parent_key = MONO_ROW, .allowed = 1},
    [MONO_YE] = {.key = 0x0a, .property = MONO, .parent_key = MONO_ROW, .allowed = 1},
    [MONO_R] = {.key = 0x09, .property = MONO, .parent_key = MONO_ROW, .allowed = 1},
    [MONO_G] = {.key = 0x0b, .property = MONO, .parent_key = MONO_ROW, .allowed = 1},
    [SEPIA] = {.key = 0x05, .property = FILM, .allowed = 1},
};
static struct Focalized_XppChoices choices;
static struct Focalized_XppLivePicker live;

/* The stock store: the film in use and each group's remembered filter, as row keys. */
static unsigned int film, acros, mono;
static unsigned int applies, refuse_from;
static unsigned int trace[16];

int Focalized_xppMenuApplyGroupChoice(const struct Focalized_XppChoices *list, unsigned int index,
                                      unsigned int *group_held)
{
    const struct Focalized_XppChoice *choice = &list->choice[index];
    if (index >= list->count || !choice->allowed || applies >= refuse_from) return 0;
    if (applies < sizeof trace / sizeof trace[0]) trace[applies] = index;
    ++applies;
    /* The parent row first: the film takes the group's remembered filter, which the filter's
     * own property then reads. Then the filter's row, which stores the filter and the film. */
    if (choice->parent_key) {
        film = choice->property == ACROS ? acros : mono;
        if (group_held) *group_held = film;
    }
    if (choice->property == ACROS) acros = choice->key;
    if (choice->property == MONO) mono = choice->key;
    film = choice->key;
    return 1;
}

int Focalized_xppMenuApplyChoice(const struct Focalized_XppChoices *list, unsigned int index)
{
    return Focalized_xppMenuApplyGroupChoice(list, index, 0);
}

static void open_on(unsigned int current, unsigned int acros_holds, unsigned int mono_holds)
{
    choices = (struct Focalized_XppChoices){.property = FILM, .count = CHOICES,
                                            .allowed_count = CHOICES, .current = current,
                                            .live = 1, .capacity = CHOICES, .choice = rows};
    film = rows[current].key;
    acros = rows[acros_holds].key;
    mono = rows[mono_holds].key;
    applies = 0;
    refuse_from = ~0u;
    Focalized_xppLiveOpen(&choices, &live);
}

/* Move the focus a choice at a time; the number of choices stock refused on the way. */
static unsigned int walk(unsigned int from, unsigned int to)
{
    unsigned int index = from, refused = 0;
    while (index != to) {
        index += to > from ? 1 : -1;
        refused += !Focalized_xppLiveApply(&choices, &live, index);
    }
    return refused;
}

UTEST(live_picker, the_focus_passing_every_filter_leaves_each_group_its_own)
{
    open_on(PROVIA, ACROS_STD, MONO_STD);
    ASSERT_EQ(0u, walk(PROVIA, SEPIA));
    EXPECT_EQ(rows[SEPIA].key, film);
    EXPECT_EQ(rows[ACROS_STD].key, acros);
    EXPECT_EQ(rows[MONO_STD].key, mono);
    EXPECT_EQ((unsigned int)SEPIA, live.applied);
    /* One apply a choice, and one more for each group the focus left on another filter. */
    EXPECT_EQ(10u + 2u, applies);
    ASSERT_EQ(0u, walk(SEPIA, PROVIA));
    EXPECT_EQ(rows[PROVIA].key, film);
    EXPECT_EQ(rows[ACROS_STD].key, acros);
    EXPECT_EQ(rows[MONO_STD].key, mono);
    /* Upward the focus leaves each group on the filter it held: nothing to take back. */
    EXPECT_EQ(12u + 10u, applies);
}

UTEST(live_picker, a_group_takes_back_a_filter_that_is_not_its_first)
{
    open_on(ETERNA, ACROS_R, MONO_G);
    ASSERT_EQ(0u, walk(ETERNA, SEPIA));
    EXPECT_EQ(rows[ACROS_R].key, acros);
    EXPECT_EQ(rows[MONO_G].key, mono);
    EXPECT_EQ(rows[SEPIA].key, film);
    ASSERT_EQ(0u, walk(SEPIA, ETERNA));
    EXPECT_EQ(rows[ACROS_R].key, acros);
    EXPECT_EQ(rows[MONO_G].key, mono);
    EXPECT_EQ(rows[ETERNA].key, film);
}

UTEST(live_picker, the_filter_the_picker_is_left_on_stays_with_its_group)
{
    open_on(PROVIA, ACROS_STD, MONO_STD);
    ASSERT_EQ(0u, walk(PROVIA, ACROS_R));
    EXPECT_EQ(rows[ACROS_R].key, film);
    EXPECT_EQ(rows[ACROS_R].key, acros);
    EXPECT_EQ(rows[MONO_STD].key, mono);
    EXPECT_EQ((unsigned int)ACROS_R, live.applied);
    EXPECT_EQ((unsigned int)ACROS_STD, live.group_held);
}

UTEST(live_picker, a_picker_opened_on_a_filter_gives_its_group_that_filter_back)
{
    open_on(ACROS_R, ACROS_R, MONO_STD);
    EXPECT_EQ((unsigned int)ACROS_R, live.group_held);
    ASSERT_EQ(0u, walk(ACROS_R, ACROS_G));
    ASSERT_EQ(0u, walk(ACROS_G, MONO_YE));
    EXPECT_EQ(rows[ACROS_R].key, acros);
    EXPECT_EQ(rows[MONO_YE].key, mono);
    ASSERT_EQ(0u, walk(MONO_YE, SEPIA));
    EXPECT_EQ(rows[ACROS_R].key, acros);
    EXPECT_EQ(rows[MONO_STD].key, mono);
}

UTEST(live_picker, a_choice_reached_directly_takes_the_left_group_back_first)
{
    open_on(PROVIA, ACROS_YE, MONO_STD);
    ASSERT_EQ(1, Focalized_xppLiveApply(&choices, &live, ACROS_G)); /* a tap on the strip */
    ASSERT_EQ(1, Focalized_xppLiveApply(&choices, &live, ETERNA));
    EXPECT_EQ(3u, applies);
    EXPECT_EQ((unsigned int)ACROS_G, trace[0]);
    EXPECT_EQ((unsigned int)ACROS_YE, trace[1]);
    EXPECT_EQ((unsigned int)ETERNA, trace[2]);
    EXPECT_EQ(rows[ACROS_YE].key, acros);
    EXPECT_EQ(rows[ETERNA].key, film);
}

UTEST(live_picker, the_opening_choice_given_back_leaves_every_group_its_own)
{
    /* From a filter to a film of no group. */
    open_on(PROVIA, ACROS_YE, MONO_R);
    ASSERT_EQ(0u, walk(PROVIA, MONO_G));
    ASSERT_EQ(1, Focalized_xppLiveApply(&choices, &live, choices.current));
    EXPECT_EQ(rows[PROVIA].key, film);
    EXPECT_EQ(rows[ACROS_YE].key, acros);
    EXPECT_EQ(rows[MONO_R].key, mono);
    /* From a filter to the filter of the same group the picker opened on, and of another. */
    open_on(ACROS_R, ACROS_R, MONO_STD);
    ASSERT_EQ(0u, walk(ACROS_R, ACROS_G));
    ASSERT_EQ(1, Focalized_xppLiveApply(&choices, &live, choices.current));
    EXPECT_EQ(rows[ACROS_R].key, film);
    EXPECT_EQ(rows[ACROS_R].key, acros);
    ASSERT_EQ(0u, walk(ACROS_R, MONO_YE));
    ASSERT_EQ(1, Focalized_xppLiveApply(&choices, &live, choices.current));
    EXPECT_EQ(rows[ACROS_R].key, film);
    EXPECT_EQ(rows[ACROS_R].key, acros);
    EXPECT_EQ(rows[MONO_STD].key, mono);
}

UTEST(live_picker, a_refused_choice_leaves_the_camera_on_what_it_holds)
{
    open_on(PROVIA, ACROS_STD, MONO_STD);
    ASSERT_EQ(0u, walk(PROVIA, ACROS_G));
    /* Stock refuses the group's own filter: the focus cannot leave the group yet. */
    refuse_from = applies;
    EXPECT_EQ(0, Focalized_xppLiveApply(&choices, &live, SEPIA));
    EXPECT_EQ((unsigned int)ACROS_G, live.applied);
    EXPECT_EQ(rows[ACROS_G].key, film);
    /* Stock takes the group's filter and refuses the next film: the camera holds that filter. */
    refuse_from = applies + 1;
    EXPECT_EQ(0, Focalized_xppLiveApply(&choices, &live, SEPIA));
    EXPECT_EQ((unsigned int)ACROS_STD, live.applied);
    EXPECT_EQ(rows[ACROS_STD].key, film);
    EXPECT_EQ(rows[ACROS_STD].key, acros);
    refuse_from = ~0u;
    EXPECT_EQ(1, Focalized_xppLiveApply(&choices, &live, SEPIA));
    EXPECT_EQ(rows[SEPIA].key, film);
    EXPECT_EQ(rows[ACROS_STD].key, acros);
}

UTEST(live_picker, a_picker_that_holds_none_of_its_choices_applies_the_first_it_reaches)
{
    open_on(PROVIA, ACROS_STD, MONO_STD);
    choices.current = CHOICES;
    Focalized_xppLiveOpen(&choices, &live);
    EXPECT_EQ((unsigned int)CHOICES, live.applied);
    EXPECT_EQ((unsigned int)CHOICES, live.group_held);
    EXPECT_EQ(1, Focalized_xppLiveApply(&choices, &live, MONO_R));
    EXPECT_EQ(1, Focalized_xppLiveApply(&choices, &live, PROVIA));
    EXPECT_EQ(rows[MONO_STD].key, mono);
    EXPECT_EQ(0, Focalized_xppLiveApply(&choices, &live, CHOICES));
}

UTEST_MAIN()
