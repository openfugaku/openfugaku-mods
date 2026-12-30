/* The page number of an assignment list with more than nine pages, compiled from menu_entries.c (test_assignment_page.py
 * puts the engine's own function in engine_functions.h). Stock draws each button's title from its own object and call
 * site: every one gets the page and total, and no other object does. */
#include <assert.h>
#include <stdint.h>

enum { OBJECT_TYPE = 0xc, OBJECT_TEXT_ORIGIN = 0x10, ART_GROUP = 0x38 / 4, ART_COLOR = 0x3c / 4 };
#define XPP_FN_ASSIGN_TITLE_TYPE 9u
#define XPP_ASSIGN_PAGE_FIRST_ICON 0x23u
#define XPP_ASSIGN_SLASH_ICON 0x17u
#define XPP_ASSIGN_ZERO_ICON 0x01u

struct menu_table { unsigned int rows_per_page; };
static const struct menu_table setup_func_set_table[1] = {{8}}, quick_table[1] = {{8}};
static const unsigned int menu_page_sprite_template[1];
static unsigned int menu_node[5], assignment_osd_page;
static int ready = 1, in_menu = 1;
static int menu_mode(void) { return in_menu; }

static unsigned int titles, icons[8], icon_count, callers;
static int draw_menu_styled(uintptr_t object, unsigned int caller)
{
    (void)object;
    callers = caller;
    ++titles;
    return 1;
}
static int draw_label_art(unsigned int caller, const unsigned int *template, unsigned int icon, int x, int y, int dx,
                          int dy, int width, int height, unsigned int color, unsigned int group)
{
    (void)template, (void)x, (void)y, (void)dx, (void)dy, (void)width, (void)height, (void)color, (void)group;
    assert(caller == callers);
    icons[icon_count++] = icon;
    return 1;
}

#include "engine_functions.h"

static int draw(unsigned int text, unsigned int type, int x, int y, unsigned int caller)
{
    static unsigned int object[24];
    unsigned int result = 0;
    object[1] = text;
    object[OBJECT_TYPE / 4] = type;
    ((short *)object)[OBJECT_TEXT_ORIGIN / 2] = (short)x;
    ((short *)object)[OBJECT_TEXT_ORIGIN / 2 + 1] = (short)y;
    titles = icon_count = 0;
    return draw_extended_assignment_page((uintptr_t)object, caller, &result);
}

int main(void)
{
    /* X-T20 2.11: titles of Fn1, Fn2 and Fn5 in one renderer, and Fn1 in the other. */
    static const unsigned int title[][2] = {{0x8b2, 0x240585c}, {0x8b3, 0x2405884}, {0x8b6, 0x24058fc}, {0x8b2, 0x24097b0}};
    unsigned int n;
    menu_node[0] = (unsigned int)(uintptr_t)setup_func_set_table;
    menu_node[4] = 78;
    for (n = 0; n < sizeof title / sizeof *title; ++n) {
        assignment_osd_page = 10;
        assert(draw(title[n][0], 9, 90, 15, title[n][1]) && titles == 1 && icon_count == 5);
        assert(icons[0] == 0x23 && icons[1] == 0x01 && icons[2] == 0x17 && icons[3] == 0x02 && icons[4] == 0x01);
        assignment_osd_page = 2;       /* stock's own 2, then the total */
        assert(draw(title[n][0], 9, 90, 15, title[n][1]) && titles == 1 && icon_count == 3);
    }

    assignment_osd_page = 10;
    assert(!draw(0x96e, 9, 100, 15, 0x240b7a4) && !titles);        /* another screen's title */
    assert(!draw(0x23, 7, 530, 15, 0x24053c8) && !titles);         /* stock's page sprite */
    menu_node[0] = (unsigned int)(uintptr_t)quick_table;
    assert(!draw(0x8b2, 9, 90, 15, 0x240585c) && !titles);         /* another list */
    menu_node[0] = (unsigned int)(uintptr_t)setup_func_set_table;
    menu_node[4] = 72;                                             /* nine pages: stock numbers them all */
    assignment_osd_page = 9;
    assert(!draw(0x8b2, 9, 90, 15, 0x240585c) && !titles);
    return 0;
}
