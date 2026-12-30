/* The tabbed function sheet of the Fn buttons and the Q menu (assignment_tabs.c),
 * on a body with ten functions and three buttons. */
#include "../assignment_tabs.h"
#include <stdio.h>
#include <string.h>
#include "utest.h"

static const struct { const char *name, *heading; unsigned char tab, none, mod, off; } functions[] = {
    {"ISO", 0, FOCALIZED_ASSIGNMENT_SHOOTING, 0, 0, 0},
    {"FILM", 0, FOCALIZED_ASSIGNMENT_IMAGE, 0, 0, 0},
    {"GRAIN", "EFFECTS", FOCALIZED_ASSIGNMENT_IMAGE, 0, 1, 0},
    {"AF MODE", 0, FOCALIZED_ASSIGNMENT_FOCUS, 0, 0, 0},
    {"WB", 0, FOCALIZED_ASSIGNMENT_IMAGE, 0, 0, 0},
    {"NONE", 0, 0, 1, 0, 0},
    {"BLOOM", "EFFECTS", FOCALIZED_ASSIGNMENT_IMAGE, 0, 1, 1},
    {"DRIVE", 0, FOCALIZED_ASSIGNMENT_SHOOTING, 0, 0, 0},
    {"TIMER", 0, FOCALIZED_ASSIGNMENT_SHOOTING, 0, 0, 0},
    {"METER", 0, FOCALIZED_ASSIGNMENT_SHOOTING, 0, 0, 0},
};
enum { COUNT = sizeof functions / sizeof *functions };

int Focalized_assignmentPlace(int quick, uint32_t key, struct Focalized_AssignmentPlace *out)
{
    (void)quick;
    *out = (struct Focalized_AssignmentPlace){functions[key - 100].heading, functions[key - 100].tab,
                                              functions[key - 100].none, functions[key - 100].mod};
    return 1;
}
void Focal_textSet(struct Focal_Text *out, const char *text)
{
    snprintf(out->utf8, sizeof out->utf8, "%s", text);
}

static uint32_t key(const void *context, unsigned int choice) { (void)context; return 100 + choice; }
static int row(const void *context, unsigned int choice, struct Focal_Row *out)
{
    (void)context;
    memset(out, 0, sizeof *out);
    Focal_textSet(&out->label, functions[choice].name);
    Focal_textSet(&out->value, "the body's own tag");
    return 1;
}
static int allowed(const void *context, unsigned int choice) { (void)context; return !functions[choice].off; }
static void slot_name(const void *context, unsigned int slot, struct Focal_Text *out)
{
    (void)context;
    snprintf(out->utf8, sizeof out->utf8, "Fn%u", slot + 1);
}

static int open_sheet(int quick, unsigned int first, unsigned int target, int swaps)
{
    const struct Focalized_AssignmentSource source = {
        .key = key, .row = row, .allowed = allowed, .slot_name = slot_name,
        .swaps = (unsigned char)swaps};
    const uint32_t held[3] = {first, 101, 103};     /* Fn2 FILM, Fn3 AF MODE */
    return Focalized_assignmentOpen(quick, &source, COUNT, held, 3, target);
}
static int start(unsigned int first, unsigned int target, int swaps)
{
    return open_sheet(0, first, target, swaps);
}

/* "TAB|label=value,..." with # before a heading and > before the row in focus. */
static const char *page(void)
{
    static char text[1024];
    size_t used = (size_t)snprintf(text, sizeof text, "%s|", Focalized_assignmentTabName());
    for (unsigned int i = 0; i < Focalized_assignmentCount(); ++i) {
        struct Focal_Row out;
        if (!Focalized_assignmentRow(i, &out)) return "no row";
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s%s%s%s%s", i ? "," : "",
            i == Focalized_assignmentFocus() ? ">" : "", out.label_secondary ? "#" : "",
            out.label.utf8, out.value.utf8[0] ? "=" : "", out.value.utf8);
    }
    return text;
}
static int pick(void)
{
    unsigned int index = 0;
    const unsigned int kind = Focalized_assignmentPick(Focalized_assignmentFocus(), &index);
    return (int)(kind * 100 + index);
}

UTEST(assignment_tabs, opens_on_the_tab_and_row_of_what_the_button_holds)
{
    ASSERT_TRUE(start(107, 0, 1));
    EXPECT_STREQ("SHOOTING|ISO,>DRIVE,TIMER,METER", page());
    EXPECT_EQ(1, Focalized_assignmentCurrent());
    EXPECT_EQ(107, pick());
}

UTEST(assignment_tabs, groups_stand_under_their_heading_with_the_other_buttons_named)
{
    start(107, 0, 1);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IMAGE);
    EXPECT_STREQ("I.Q.|>FILM=Fn2,WB,#EFFECTS,GRAIN=MOD,BLOOM=MOD", page());
    /* The step passes the heading and the function that is off, and wraps. */
    Focalized_assignmentStep(1);
    Focalized_assignmentStep(1);
    EXPECT_EQ(102, pick());
    Focalized_assignmentStep(1);
    EXPECT_EQ(101, pick());
    Focalized_assignmentStep(-1);
    EXPECT_EQ(102, pick());
}

UTEST(assignment_tabs, turning_skips_empty_tabs_and_each_tab_keeps_its_row)
{
    static const unsigned int tabs[] = {FOCALIZED_ASSIGNMENT_IN_USE, FOCALIZED_ASSIGNMENT_IMAGE,
                                        FOCALIZED_ASSIGNMENT_FOCUS, FOCALIZED_ASSIGNMENT_SHOOTING};
    start(107, 0, 1);
    Focalized_assignmentStep(1);
    for (unsigned int i = 0; i < 4; ++i) {
        Focalized_assignmentTurn(1);
        EXPECT_EQ(tabs[i], Focalized_assignmentTab());
    }
    EXPECT_EQ(108, pick());
    Focalized_assignmentTurn(-1);
    EXPECT_EQ((unsigned int)FOCALIZED_ASSIGNMENT_FOCUS, Focalized_assignmentTab());
}

UTEST(assignment_tabs, in_use_offers_none_and_the_other_buttons)
{
    start(107, 0, 1);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IN_USE);
    EXPECT_STREQ("IN USE|>NONE,#SWAP WITH A BUTTON,FILM=Fn2,AF MODE=Fn3", page());
    EXPECT_EQ(105, pick());
    Focalized_assignmentStep(1);
    EXPECT_EQ(201, pick());     /* button 1, not a function */
    EXPECT_EQ(1, Focalized_assignmentShown(Focalized_assignmentFocus()));
}

UTEST(assignment_tabs, a_body_that_cannot_swap_offers_no_swap)
{
    start(107, 0, 0);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IN_USE);
    EXPECT_STREQ("IN USE|>NONE", page());
}

UTEST(assignment_tabs, an_empty_button_opens_in_use_on_none)
{
    start(105, 0, 0);
    EXPECT_STREQ("IN USE|>NONE", page());
}

UTEST(assignment_tabs, a_q_swap_needs_both_functions_selectable)
{
    struct Focal_Row out;
    /* Tile 1 holds BLOOM, which is off: no other tile can take it. */
    open_sheet(1, 106, 1, 1);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IN_USE);
    EXPECT_STREQ("IN USE|>NONE,#SWAP WITH A TILE,BLOOM=Fn1,AF MODE=Fn3", page());
    ASSERT_TRUE(Focalized_assignmentRow(2, &out));
    EXPECT_TRUE(out.disabled);
    EXPECT_FALSE(Focalized_assignmentAllowed(2));
    EXPECT_TRUE(Focalized_assignmentAllowed(3));
    Focalized_assignmentStep(1);
    EXPECT_EQ(202, pick());
    /* Nor can tile 1 take another's while its own is off. */
    open_sheet(1, 106, 0, 1);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IN_USE);
    EXPECT_FALSE(Focalized_assignmentAllowed(2));
    EXPECT_FALSE(Focalized_assignmentAllowed(3));
    /* A button is assigned directly: the same swaps stay. */
    start(106, 0, 1);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IN_USE);
    EXPECT_TRUE(Focalized_assignmentAllowed(2));
    EXPECT_TRUE(Focalized_assignmentAllowed(3));
}

UTEST(assignment_tabs, recent_lists_the_last_four_newest_first_without_none)
{
    static const unsigned char taken[] = {0, 1, 2, 3, 0, 5, 4};
    start(107, 0, 0);
    for (unsigned int i = 0; i < sizeof taken; ++i) Focalized_assignmentTook(taken[i]);
    Focalized_assignmentClose();
    EXPECT_FALSE(Focalized_assignmentOpened());
    start(107, 0, 0);
    Focalized_assignmentShow(FOCALIZED_ASSIGNMENT_IN_USE);
    EXPECT_STREQ("IN USE|>NONE,#RECENT,WB,ISO,AF MODE=Fn3,GRAIN=MOD", page());
}

UTEST_MAIN()
